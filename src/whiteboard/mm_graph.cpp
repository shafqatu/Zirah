// Mermaid readers: Flowcharts, state, block, architecture, requirement and C4 diagrams.
//
// Every reader scans its lines by hand (no regular expressions that could
// backtrack on a long line), keeps counts capped, and lays its shapes out with
// Whiteboard's own layout: a layered drawing (graphlayout.h) for flowcharts,
// state, requirement and C4 diagrams, a grid for block diagrams, and a grid
// placed by the joining sides for architecture diagrams.
#include "mermaid.h"

#include "graphlayout.h"

#include <QHash>
#include <QLineF>
#include <QObject>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <functional>

namespace Wb::Mermaid
{
namespace
{
constexpr int kMaxNodes = 2000;
constexpr int kMaxEdges = 4000;
constexpr int kMaxDepth = 40;
const QColor kInk(0x1E, 0x29, 0x3B);

QString tr(const char *s, const char *c = nullptr, int n = -1) { return QObject::tr(s, c, n); }

Diagnostic problem(int line, int col, int len, const QString &msg) { return {line, std::max(0, col), std::max(0, len), true, msg}; }
Diagnostic skipped(int line, int col, int len, const QString &msg) { return {line, std::max(0, col), std::max(0, len), false, msg}; }

// "1 arrow", "3 arrows" (no plural translations are shipped)
QString counted(int n, const QString &one, const QString &many) { return (n == 1 ? one : many).arg(n); }

QString linksSkipped() { return tr("Skipped: links and click actions never run on the board."); }

// ---- scanning ---------------------------------------------------------------------------

int skipSpaces(const QString &t, int p)
{
    while (p < t.size() && t[p].isSpace()) ++p;
    return p;
}

bool wordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

// An id: letters, digits and _, with - or . inside it (never where an arrow starts)
int idEnd(const QString &t, int p)
{
    const int n = int(t.size());
    int j = p;
    while (j < n) {
        const QChar c = t[j];
        if (wordChar(c)) { ++j; continue; }
        if ((c == QLatin1Char('-') || c == QLatin1Char('.')) && j > p && j + 1 < n && wordChar(t[j + 1])) { ++j; continue; }
        break;
    }
    return j;
}

// The first word of a statement (letters, digits, _ and -)
QString leadingWord(const QString &t)
{
    int j = 0;
    while (j < t.size() && (wordChar(t[j]) || t[j] == QLatin1Char('-'))) ++j;
    return t.left(j);
}

bool startsWithWord(const QString &t, const QString &w)
{
    if (!t.startsWith(w)) return false;
    return t.size() == w.size() || !(wordChar(t[w.size()]) || t[w.size()] == QLatin1Char('-'));
}

// One statement: a line, or part of one split at ;
struct Stmt {
    int line = 0;       // 1-based
    int col = 0;        // where `t` starts in the line
    QString t;          // trimmed
    int firstLen = -1;  // statements joined from several lines: how much of `t` is on the first
};

QList<Stmt> splitLine(const QString &code, int line, bool semicolons)
{
    QList<Stmt> out;
    auto push = [&](int a, int b) {
        while (a < b && code[a].isSpace()) ++a;
        while (b > a && code[b - 1].isSpace()) --b;
        if (b > a) out << Stmt{line, a, code.mid(a, b - a)};
    };
    int start = 0;
    if (semicolons) {
        bool quoted = false;
        int depth = 0;
        for (int i = 0; i < code.size(); ++i) {
            const QChar c = code[i];
            if (c == QLatin1Char('"')) quoted = !quoted;
            else if (quoted) continue;
            else if (c == QLatin1Char('[') || c == QLatin1Char('(') || c == QLatin1Char('{')) ++depth;
            else if (c == QLatin1Char(']') || c == QLatin1Char(')') || c == QLatin1Char('}')) depth = std::max(0, depth - 1);
            else if (c == QLatin1Char(';') && depth == 0) {
                push(start, i);
                start = i + 1;
            }
        }
    }
    push(start, int(code.size()));
    return out;
}

// accTitle / accDescr lines (and accDescr { … } blocks) are left out quietly.
// Returns true when line `i` is one; `i` moves past a block.
bool skipAccessibility(const Source &s, int &i)
{
    const QString t = s.code[i].trimmed();
    if (startsWithWord(t, QStringLiteral("accTitle")) || (t.startsWith(QLatin1String("accDescr")) && !t.contains(QLatin1Char('{'))))
        return true;
    if (t.startsWith(QLatin1String("accDescr")) && t.contains(QLatin1Char('{'))) {
        if (t.contains(QLatin1Char('}'))) return true;
        while (i + 1 < s.count() && !s.code[i + 1].contains(QLatin1Char('}'))) ++i;
        if (i + 1 < s.count()) ++i;
        return true;
    }
    return false;
}

// The words after a keyword ("title Release plan"), with where they are
struct Words {
    QString text;
    int from = -1, to = -1;
};

Words restAfter(const Stmt &st, int p)
{
    Words w;
    p = skipSpaces(st.t, p);
    int e = int(st.t.size());
    while (e > p && st.t[e - 1].isSpace()) --e;
    if (e <= p) return w;
    w.text = st.t.mid(p, e - p);
    w.from = st.col + p;
    w.to = st.col + e;
    return w;
}

// A list split at commas outside quotes and parentheses
QStringList splitTop(const QString &t, QChar sep = QLatin1Char(','))
{
    QStringList out;
    int depth = 0, start = 0;
    bool quoted = false;
    for (int i = 0; i < t.size(); ++i) {
        const QChar c = t[i];
        if (c == QLatin1Char('"')) quoted = !quoted;
        else if (quoted) continue;
        else if (c == QLatin1Char('(')) ++depth;
        else if (c == QLatin1Char(')')) depth = std::max(0, depth - 1);
        else if (c == sep && depth == 0) {
            out << t.mid(start, i - start);
            start = i + 1;
        }
    }
    out << t.mid(start);
    return out;
}

// ---- styles (classDef, class, style, linkStyle) ---------------------------------------------

struct Css {
    QColor fill, stroke, color;
    qreal width = -1, opacity = -1;
    int dash = -1;              // Dash: 0 solid, 1 dashed, 2 dotted
    bool noFill = false;
    QStringList unknown;        // what the board doesn't draw
    bool any() const { return fill.isValid() || stroke.isValid() || color.isValid() || width >= 0 || dash >= 0 || opacity >= 0 || noFill; }
    void merge(const Css &o)
    {
        if (o.fill.isValid()) { fill = o.fill; noFill = false; }
        if (o.noFill) { noFill = true; fill = QColor(); }
        if (o.stroke.isValid()) stroke = o.stroke;
        if (o.color.isValid()) color = o.color;
        if (o.width >= 0) width = o.width;
        if (o.opacity >= 0) opacity = o.opacity;
        if (o.dash >= 0) dash = o.dash;
    }
};

qreal numberPrefix(const QString &v, bool *ok)
{
    int j = 0;
    while (j < v.size() && (v[j].isDigit() || v[j] == QLatin1Char('.'))) ++j;
    return v.left(j).toDouble(ok);
}

Css parseCss(const QString &spec)
{
    Css c;
    const QStringList parts = splitTop(QString(spec).replace(QLatin1Char(';'), QLatin1Char(',')));
    for (const QString &part : parts) {
        const int colon = int(part.indexOf(QLatin1Char(':')));
        if (colon < 0) continue;
        const QString k = part.left(colon).trimmed().toLower();
        QString v = part.mid(colon + 1).trimmed();
        v.remove(QStringLiteral("!important"));
        v = v.trimmed();
        if (k.isEmpty()) continue;
        if (k == QLatin1String("fill") || k == QLatin1String("background") || k == QLatin1String("background-color")) {
            if (v == QLatin1String("none") || v == QLatin1String("transparent")) c.noFill = true;
            else if (const QColor col = colourFrom(v); col.isValid()) c.fill = col;
            else c.unknown << k;
        } else if (k == QLatin1String("stroke") || k == QLatin1String("border-color")) {
            if (const QColor col = colourFrom(v); col.isValid()) c.stroke = col;
            else if (v != QLatin1String("none")) c.unknown << k;
        } else if (k == QLatin1String("color")) {
            if (const QColor col = colourFrom(v); col.isValid()) c.color = col;
            else c.unknown << k;
        } else if (k == QLatin1String("stroke-width") || k == QLatin1String("border-width")) {
            bool ok = false;
            const qreal w = numberPrefix(v, &ok);
            if (ok) c.width = std::clamp<qreal>(w, 0.5, 12);
            else c.unknown << k;
        } else if (k == QLatin1String("stroke-dasharray")) {
            bool ok = false;
            const qreal first = numberPrefix(v, &ok);
            if (v == QLatin1String("none") || (ok && first <= 0)) c.dash = 0;
            else if (ok) c.dash = first <= 2.5 ? 2 : 1;
            else c.unknown << k;
        } else if (k == QLatin1String("opacity")) {
            bool ok = false;
            const qreal op = numberPrefix(v, &ok);
            if (ok) c.opacity = std::clamp<qreal>(op, 0.1, 1);
        } else if (k == QLatin1String("fill-opacity") || k == QLatin1String("stroke-opacity")) {
            // the board draws fills whole
        } else {
            c.unknown << k;
        }
    }
    c.unknown.removeDuplicates();
    return c;
}

void applyCss(Item &it, const Css &c, bool shape = true)
{
    if (!c.any()) return;
    if (shape && it.e.type != Type::Text) {
        if (c.fill.isValid()) {
            it.e.fillKind = Fill::Solid;
            it.e.fill = c.fill;
        } else if (c.noFill) {
            it.e.fillKind = Fill::None;
        }
    }
    // The board draws a shape's words in its line colour
    if (c.stroke.isValid()) it.e.stroke = c.stroke;
    else if (c.color.isValid()) it.e.stroke = c.color;
    if (it.e.type == Type::Text && c.color.isValid()) it.e.stroke = c.color;
    if (c.width >= 0 && it.e.type != Type::Text) it.e.width = c.width;
    if (c.dash >= 0 && it.e.type != Type::Text) it.e.dash = Dash(c.dash);
    if (c.opacity >= 0) it.e.opacity = c.opacity;
    it.styled = true;
}

void warnUnknownCss(QList<Diagnostic> &d, const Css &c, int line, int col, int len)
{
    if (c.unknown.isEmpty()) return;
    QStringList quoted;
    for (const QString &k : c.unknown) quoted << QStringLiteral("“%1”").arg(k);
    d << skipped(line, col, len, tr("Skipped: Whiteboard doesn’t draw %1 (the board uses its own type and look).").arg(quoted.join(QStringLiteral(", "))));
}

// classDef / class / style, shared by the kinds that have them
struct Styles {
    QHash<QString, Css> classes;                 // classDef name → style
    QHash<QString, QStringList> classOf;         // thing id → class names, in order
    QHash<QString, Css> styleOf;                 // thing id → style
    QHash<QString, QList<int>> linesOf;          // thing id → lines that style it

    // Returns true when the statement was one of them
    bool read(const Stmt &st, QList<Diagnostic> &d)
    {
        const QString w = leadingWord(st.t);
        if (w == QLatin1String("classDef")) {
            const int p = skipSpaces(st.t, int(w.size()));
            int e = p;
            while (e < st.t.size() && !st.t[e].isSpace()) ++e;
            const QStringList names = st.t.mid(p, e - p).split(QLatin1Char(','), Qt::SkipEmptyParts);
            const QString spec = st.t.mid(e).trimmed();
            if (names.isEmpty()) {
                d << problem(st.line, st.col, int(st.t.size()), tr("classDef needs a name and a style, like: classDef done fill:#BBF7D0"));
                return true;
            }
            const Css c = parseCss(spec);
            warnUnknownCss(d, c, st.line, st.col + e, int(st.t.size()) - e);
            for (const QString &n : names) {
                Css merged = classes.value(n.trimmed());
                merged.merge(c);
                classes.insert(n.trimmed(), merged);
            }
            return true;
        }
        if (w == QLatin1String("class")) {
            // class a,b name
            const QString rest = st.t.mid(w.size()).trimmed();
            const int sp = int(rest.lastIndexOf(QLatin1Char(' ')));
            if (sp < 0) {
                d << problem(st.line, st.col, int(st.t.size()), tr("class needs the shapes and a class name, like: class pub done"));
                return true;
            }
            const QStringList ids = rest.left(sp).split(QLatin1Char(','), Qt::SkipEmptyParts);
            const QStringList names = rest.mid(sp + 1).trimmed().split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (QString id : ids) {
                id = id.trimmed();
                if (id.isEmpty()) continue;
                for (const QString &n : names) classOf[id] << n.trimmed();
                linesOf[id] << st.line;
            }
            return true;
        }
        if (w == QLatin1String("style")) {
            const int p = skipSpaces(st.t, int(w.size()));
            int e = p;
            while (e < st.t.size() && !st.t[e].isSpace()) ++e;
            const QString id = st.t.mid(p, e - p);
            if (id.isEmpty()) {
                d << problem(st.line, st.col, int(st.t.size()), tr("style needs a shape and a style, like: style pub fill:#BBF7D0"));
                return true;
            }
            const Css c = parseCss(st.t.mid(e));
            warnUnknownCss(d, c, st.line, st.col + e, int(st.t.size()) - e);
            Css merged = styleOf.value(id);
            merged.merge(c);
            styleOf.insert(id, merged);
            linesOf[id] << st.line;
            return true;
        }
        return false;
    }

    void addClass(const QString &id, const QString &name) { classOf[id] << name; }

    // The style for one thing: default class (when it has none), its classes, then its own style
    Css styleFor(const QString &id) const
    {
        Css c;
        const QStringList names = classOf.value(id);
        if (names.isEmpty() && classes.contains(QStringLiteral("default"))) c.merge(classes.value(QStringLiteral("default")));
        for (const QString &n : names) c.merge(classes.value(n));
        if (styleOf.contains(id)) c.merge(styleOf.value(id));
        return c;
    }
};

// ---- shapes -------------------------------------------------------------------------------

enum class Shape {
    Rect, Round, Stadium, Subroutine, Cylinder, Circle, DoubleCircle, Flag, Diamond, Hexagon, LeanRight, LeanLeft,
    TrapBottom, TrapTop, Document, SmallCircle, FramedCircle, Bar, TextOnly, Card, Triangle, FlipTriangle, Hourglass,
    Sloped, Cloud, Choice
};

bool shapeFromName(const QString &nameIn, Shape *out)
{
    const QString n = nameIn.trimmed().toLower();
    static const QHash<QString, Shape> names = {
        {"rect", Shape::Rect}, {"rectangle", Shape::Rect}, {"proc", Shape::Rect}, {"process", Shape::Rect},
        {"div-rect", Shape::Rect}, {"div-proc", Shape::Rect}, {"divided-rectangle", Shape::Rect}, {"divided-process", Shape::Rect},
        {"win-pane", Shape::Rect}, {"internal-storage", Shape::Rect}, {"window-pane", Shape::Rect},
        {"st-rect", Shape::Rect}, {"procs", Shape::Rect}, {"processes", Shape::Rect}, {"stacked-rectangle", Shape::Rect},
        {"tag-rect", Shape::Rect}, {"tagged-rectangle", Shape::Rect}, {"tag-proc", Shape::Rect}, {"tagged-process", Shape::Rect},
        {"bolt", Shape::Rect}, {"com-link", Shape::Rect}, {"lightning-bolt", Shape::Rect}, {"flag", Shape::Rect}, {"paper-tape", Shape::Rect},
        {"rounded", Shape::Round}, {"event", Shape::Round}, {"delay", Shape::Round}, {"half-rounded-rectangle", Shape::Round},
        {"curv-trap", Shape::Round}, {"display", Shape::Round}, {"curved-trapezoid", Shape::Round},
        {"bow-rect", Shape::Round}, {"stored-data", Shape::Round}, {"bow-tie-rectangle", Shape::Round},
        {"stadium", Shape::Stadium}, {"pill", Shape::Stadium}, {"terminal", Shape::Stadium},
        {"fr-rect", Shape::Subroutine}, {"subprocess", Shape::Subroutine}, {"subproc", Shape::Subroutine},
        {"framed-rectangle", Shape::Subroutine}, {"subroutine", Shape::Subroutine},
        {"lin-rect", Shape::Subroutine}, {"lined-rectangle", Shape::Subroutine}, {"lined-proc", Shape::Subroutine},
        {"lined-process", Shape::Subroutine}, {"shaded-process", Shape::Subroutine},
        {"cyl", Shape::Cylinder}, {"database", Shape::Cylinder}, {"db", Shape::Cylinder}, {"cylinder", Shape::Cylinder},
        {"h-cyl", Shape::Cylinder}, {"das", Shape::Cylinder}, {"horizontal-cylinder", Shape::Cylinder},
        {"lin-cyl", Shape::Cylinder}, {"disk", Shape::Cylinder}, {"lined-cylinder", Shape::Cylinder},
        {"circle", Shape::Circle}, {"circ", Shape::Circle}, {"cross-circ", Shape::Circle}, {"summary", Shape::Circle},
        {"crossed-circle", Shape::Circle},
        {"dbl-circ", Shape::DoubleCircle}, {"double-circle", Shape::DoubleCircle},
        {"diam", Shape::Diamond}, {"decision", Shape::Diamond}, {"diamond", Shape::Diamond}, {"question", Shape::Diamond},
        {"hex", Shape::Hexagon}, {"hexagon", Shape::Hexagon}, {"prepare", Shape::Hexagon},
        {"notch-pent", Shape::Hexagon}, {"loop-limit", Shape::Hexagon}, {"notched-pentagon", Shape::Hexagon},
        {"lean-r", Shape::LeanRight}, {"lean-right", Shape::LeanRight}, {"in-out", Shape::LeanRight},
        {"lean-l", Shape::LeanLeft}, {"lean-left", Shape::LeanLeft}, {"out-in", Shape::LeanLeft},
        {"trap-b", Shape::TrapBottom}, {"priority", Shape::TrapBottom}, {"trapezoid-bottom", Shape::TrapBottom}, {"trapezoid", Shape::TrapBottom},
        {"trap-t", Shape::TrapTop}, {"manual", Shape::TrapTop}, {"trapezoid-top", Shape::TrapTop}, {"inv-trapezoid", Shape::TrapTop},
        {"doc", Shape::Document}, {"document", Shape::Document}, {"docs", Shape::Document}, {"documents", Shape::Document},
        {"st-doc", Shape::Document}, {"stacked-document", Shape::Document}, {"lin-doc", Shape::Document},
        {"lined-document", Shape::Document}, {"tag-doc", Shape::Document}, {"tagged-document", Shape::Document},
        {"sm-circ", Shape::SmallCircle}, {"small-circle", Shape::SmallCircle}, {"start", Shape::SmallCircle},
        {"f-circ", Shape::FramedCircle}, {"framed-circle", Shape::FramedCircle}, {"stop", Shape::FramedCircle},
        {"fork", Shape::Bar}, {"join", Shape::Bar},
        {"text", Shape::TextOnly}, {"brace", Shape::TextOnly}, {"comment", Shape::TextOnly}, {"brace-l", Shape::TextOnly},
        {"brace-r", Shape::TextOnly}, {"braces", Shape::TextOnly},
        {"notch-rect", Shape::Card}, {"card", Shape::Card}, {"notched-rectangle", Shape::Card},
        {"tri", Shape::Triangle}, {"extract", Shape::Triangle}, {"triangle", Shape::Triangle},
        {"flip-tri", Shape::FlipTriangle}, {"manual-file", Shape::FlipTriangle}, {"flipped-triangle", Shape::FlipTriangle},
        {"hourglass", Shape::Hourglass}, {"collate", Shape::Hourglass},
        {"sl-rect", Shape::Sloped}, {"manual-input", Shape::Sloped}, {"sloped-rectangle", Shape::Sloped},
        {"odd", Shape::Flag}, {"asymmetric", Shape::Flag},
        {"cloud", Shape::Cloud},
    };
    const auto it = names.constFind(n);
    if (it == names.constEnd()) return false;
    *out = it.value();
    return true;
}

QSizeF shapeSize(Shape sh, const QString &label, const Options &o, qreal fontSize = kLabel)
{
    const QString l = label.isEmpty() ? QStringLiteral(" ") : label;
    switch (sh) {
    case Shape::Circle:
    case Shape::DoubleCircle: {
        const QSizeF t = textSize(l, fontSize, o, 180);
        qreal d = std::max({64.0, (t.width() + 14) / 0.72, (t.height() + 8) / 0.72});
        if (sh == Shape::DoubleCircle) d += 14;
        return {d, d};
    }
    case Shape::Stadium: {
        const QSizeF t = textSize(l, fontSize, o, 220);
        return {std::max<qreal>(110, (t.width() + 16) / 0.74), std::max<qreal>(52, (t.height() + 10) / 0.74)};
    }
    case Shape::Diamond: {
        const QSizeF t = textSize(l, fontSize, o, 150);
        return {std::max<qreal>(120, (t.width() + 16) / 0.62), std::max<qreal>(72, (t.height() + 10) / 0.62)};
    }
    case Shape::Hexagon:
    case Shape::LeanRight:
    case Shape::LeanLeft:
    case Shape::TrapBottom:
    case Shape::TrapTop:
    case Shape::Flag:
    case Shape::Sloped: {
        QSizeF s = fitLabel(l, o, fontSize);
        s.setWidth(s.width() + s.height() * 0.6);
        return s;
    }
    case Shape::Cylinder: {
        const QSizeF s = fitLabel(l, o, fontSize);
        return {s.width() / 0.82, std::max<qreal>(72, s.height() / 0.62)};
    }
    case Shape::Document: {
        const QSizeF s = fitLabel(l, o, fontSize);
        return {s.width() / 0.86, s.height() / 0.72};
    }
    case Shape::Cloud: {
        const QSizeF s = fitLabel(l, o, fontSize);
        return {s.width() / 0.72, std::max<qreal>(64, s.height() / 0.62)};
    }
    case Shape::SmallCircle: return {26, 26};
    case Shape::FramedCircle: return {30, 30};
    case Shape::Bar: return {120, 12};
    case Shape::Choice: return {42, 42};
    case Shape::TextOnly: {
        const QSizeF t = textSize(l, fontSize, o, 220);
        return {t.width() + 12, t.height() + 8};
    }
    case Shape::Triangle:
    case Shape::FlipTriangle: {
        const QSizeF t = textSize(l, fontSize, o, 180);
        return {std::max<qreal>(120, (t.width() + 16) / 0.56), std::max<qreal>(80, (t.height() + 8) / 0.54)};
    }
    case Shape::Hourglass: {
        const QSizeF t = textSize(l, fontSize, o, 180);
        return {std::max<qreal>(110, t.width() * 1.6 + 20), std::max<qreal>(80, t.height() * 2.4)};
    }
    default: return fitLabel(l, o, fontSize);
    }
}

// A shape's items, with its box at (0, 0): the first is the shape itself
// (arrows join it), the rest are parts that move with it
QList<Item> shapeItems(Shape sh, const QString &key, QSizeF size, const QString &label, qreal fontSize = kLabel)
{
    const QRectF b(QPointF(0, 0), size);
    const qreal w = std::max<qreal>(1, size.width()), h = std::max<qreal>(1, size.height());
    QList<Item> out;
    auto make = [&](Type t) { return box(t, key, b, label, fontSize); };
    auto poly = [&](const QList<QPointF> &pts) {
        Item it = make(Type::Polygon);
        it.e.points = pts;
        return it;
    };
    const qreal slant = std::min<qreal>(0.3, h * 0.28 / w);
    switch (sh) {
    case Shape::Rect: out << make(Type::Rect); break;
    case Shape::Round: {
        Item it = make(Type::Rect);
        it.e.round = true;
        out << it;
        break;
    }
    case Shape::Stadium:
    case Shape::Circle: out << make(Type::Ellipse); break;
    case Shape::DoubleCircle: {
        out << make(Type::Ellipse);
        Item inner = box(Type::Ellipse, key + QStringLiteral("/inner"), b.adjusted(7, 7, -7, -7));
        out << inner;
        break;
    }
    case Shape::Subroutine: {
        const qreal k = std::min<qreal>(0.08, 12 / w);
        out << poly({{0, 0}, {k, 0}, {k, 1}, {k, 0}, {1 - k, 0}, {1 - k, 1}, {1 - k, 0}, {1, 0}, {1, 1}, {0, 1}});
        break;
    }
    case Shape::Cylinder: {
        Item it = make(Type::Symbol);
        it.e.symbol = QStringLiteral("database");
        out << it;
        break;
    }
    case Shape::Document: {
        Item it = make(Type::Symbol);
        it.e.symbol = QStringLiteral("document");
        out << it;
        break;
    }
    case Shape::Cloud: {
        Item it = make(Type::Symbol);
        it.e.symbol = QStringLiteral("cloud");
        out << it;
        break;
    }
    case Shape::Diamond:
    case Shape::Choice: out << make(Type::Diamond); break;
    case Shape::Flag: out << poly({{0, 0}, {1, 0}, {1, 1}, {0, 1}, {std::min<qreal>(0.16, h * 0.4 / w), 0.5}}); break;
    case Shape::Hexagon: out << poly({{slant, 0}, {1 - slant, 0}, {1, 0.5}, {1 - slant, 1}, {slant, 1}, {0, 0.5}}); break;
    case Shape::LeanRight: out << poly({{slant, 0}, {1, 0}, {1 - slant, 1}, {0, 1}}); break;
    case Shape::LeanLeft: out << poly({{0, 0}, {1 - slant, 0}, {1, 1}, {slant, 1}}); break;
    case Shape::TrapBottom: out << poly({{slant, 0}, {1 - slant, 0}, {1, 1}, {0, 1}}); break;
    case Shape::TrapTop: out << poly({{0, 0}, {1, 0}, {1 - slant, 1}, {slant, 1}}); break;
    case Shape::Card: out << poly({{std::min<qreal>(0.2, 14 / w), 0}, {1, 0}, {1, 1}, {0, 1}, {0, std::min<qreal>(0.4, 14 / h)}}); break;
    case Shape::Triangle: out << make(Type::Triangle); break;
    case Shape::FlipTriangle: {
        Item it = poly({{0, 0}, {1, 0}, {0.5, 1}});
        out << it;
        break;
    }
    case Shape::Hourglass: out << poly({{0, 0}, {1, 0}, {0, 1}, {1, 1}}); break;
    case Shape::Sloped: out << poly({{0, std::min<qreal>(0.35, 14 / h)}, {1, 0}, {1, 1}, {0, 1}}); break;
    case Shape::SmallCircle: {
        Item it = box(Type::Ellipse, key, b);
        it.e.fillKind = Fill::Solid;
        it.e.fill = kInk;
        it.styled = true;
        out << it;
        break;
    }
    case Shape::FramedCircle: {
        out << box(Type::Ellipse, key, b);
        Item dot = box(Type::Ellipse, key + QStringLiteral("/dot"), b.adjusted(7, 7, -7, -7));
        dot.e.fillKind = Fill::Solid;
        dot.e.fill = kInk;
        dot.styled = true;
        out << dot;
        break;
    }
    case Shape::Bar: {
        Item it = box(Type::Rect, key, b);
        it.e.fillKind = Fill::Solid;
        it.e.fill = kInk;
        it.styled = true;
        out << it;
        break;
    }
    case Shape::TextOnly: out << make(Type::Text); break;
    }
    if (out.size() > 1)
        for (Item &it : out) it.groupKey = key;
    return out;
}

// ---- the layered drawing shared by flowcharts, state, requirement and C4 diagrams --------------

struct GNode {
    QString key;
    QString cluster;            // layout path ("" for none)
    QSizeF size;
    QList<Item> items;          // [0] the shape arrows join; boxes relative to the node's top-left
    bool hidden = false;        // in the layout only (keeps an empty cluster open)
    bool snap = true;           // join on the drawn outline (symbols, polygons)
};

struct GCluster {
    QString key;                // the rectangle's item key
    QString path, parentPath;   // layout paths ("c0/c3")
    Item rect;
    QString title;
    int titleLine = -1, titleFrom = -1, titleTo = -1;
    QList<int> titleLines;
    bool region = false;        // a concurrent region inside a state: no rectangle, a dashed divider
    int dir = -1;               // its own direction (Layout::Direction), -1: the diagram's
};

struct GEdge {
    Item item;                  // joinFrom / joinTo: item keys
    QString layFrom, layTo;     // for the layout: node keys, or "#cl:<path>" for a cluster
    int minLen = 1;
    bool invisible = false;     // in the layout only
};

struct Graph {
    QList<GNode> nodes;
    QHash<QString, int> nodeAt;
    QList<GCluster> clusters;
    QList<GEdge> edges;
    Layout::Direction dir = Layout::Direction::TB;
    qreal rankGap = 60, nodeGap = 40;

    GNode &add(const GNode &n)
    {
        nodeAt.insert(n.key, int(nodes.size()));
        nodes << n;
        return nodes.last();
    }
};

struct Placed {
    QHash<QString, QRectF> boxes;    // item key → where it ended up (shapes arrows join, cluster rectangles)
    QList<QRectF> obstacles;         // node shapes
    QRectF bounds;
};

qreal dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }

// Which way a joined end leaves its box, the way the board works it out (element.cpp anchorNormal)
QPointF normalAt(const QRectF &b, QPointF at)
{
    const QPointF d((at.x() - 0.5) * std::max<qreal>(1, b.width()), (at.y() - 0.5) * std::max<qreal>(1, b.height()));
    if (std::abs(d.x()) >= std::abs(d.y())) return QPointF(d.x() >= 0 ? 1 : -1, 0);
    return QPointF(0, d.y() >= 0 ? 1 : -1);
}
qreal len(QPointF a) { return std::hypot(a.x(), a.y()); }

// The course of a joined arrow as the board draws it (element.cpp linearPath)
QList<QPointF> course(QPointF p0, QPointF n0, QPointF p1, QPointF n1, int steps = 16)
{
    const QPointF d = p1 - p0;
    const qreal l = len(d);
    if (l < 1e-6) return {p0, p1};
    const QPointF u = d / l;
    if (dot(n0, u) > 0.97 && dot(n1, -u) > 0.97) return {p0, p1};
    const qreal k = std::clamp(l * 0.4, 24.0, 160.0);
    const QPointF c0 = p0 + n0 * k, c1 = p1 + n1 * k;
    QList<QPointF> out;
    for (int i = 0; i <= steps; ++i) {
        const qreal t = qreal(i) / steps, v = 1 - t;
        out << v * v * v * p0 + 3 * v * v * t * c0 + 3 * v * t * t * c1 + t * t * t * p1;
    }
    return out;
}

bool segmentHits(QPointF a, QPointF b, const QRectF &r)
{
    // Liang–Barsky
    qreal t0 = 0, t1 = 1;
    const qreal dx = b.x() - a.x(), dy = b.y() - a.y();
    const qreal p[4] = {-dx, dx, -dy, dy};
    const qreal q[4] = {a.x() - r.left(), r.right() - a.x(), a.y() - r.top(), r.bottom() - a.y()};
    for (int i = 0; i < 4; ++i) {
        if (std::abs(p[i]) < 1e-12) {
            if (q[i] < 0) return false;
            continue;
        }
        const qreal t = q[i] / p[i];
        if (p[i] < 0) t0 = std::max(t0, t);
        else t1 = std::min(t1, t);
        if (t0 > t1) return false;
    }
    return true;
}

int hits(const QList<QPointF> &path, const QList<QRectF> &obstacles)
{
    if (path.size() < 2) return 0;
    QRectF span = QPolygonF(path).boundingRect();
    int n = 0;
    for (const QRectF &o : obstacles) {
        if (!span.intersects(o)) continue;
        for (int i = 1; i < path.size(); ++i)
            if (segmentHits(path[i - 1], path[i], o)) { ++n; break; }
    }
    return n;
}

qreal pathLength(const QList<QPointF> &p)
{
    qreal l = 0;
    for (int i = 1; i < p.size(); ++i) l += len(p[i] - p[i - 1]);
    return l;
}

// The joining point on a side, on the outline as drawn
QPointF snapSide(const Item &shape, QPointF at, bool snap)
{
    if (!snap) return at;
    const Type t = shape.e.type;
    if (t != Type::Symbol && t != Type::Triangle && t != Type::Polygon) return at;
    const QList<QPointF> a = anchorsOf(shape.e);
    if (a.size() != 4) return at;
    if (at.y() <= 0.01) return a[0];
    if (at.x() >= 0.99) return a[1];
    if (at.y() >= 0.99) return a[2];
    if (at.x() <= 0.01) return a[3];
    return at;
}

QPointF anchorIn(const QRectF &b, QPointF at) { return QPointF(b.x() + at.x() * b.width(), b.y() + at.y() * b.height()); }

// Picks the sides an arrow joins so it goes around other shapes where it can
void chooseSides(const QRectF &A, const Item *shapeA, bool snapA, const QRectF &B, const Item *shapeB, bool snapB,
                 Layout::Direction dir, const QList<QRectF> &obstacles, bool route, QPointF *fa, QPointF *ta)
{
    QPointF f, t;
    Layout::sides(A, B, dir, &f, &t);
    auto snapA_ = [&](QPointF p) { return shapeA ? snapSide(*shapeA, p, snapA) : p; };
    auto snapB_ = [&](QPointF p) { return shapeB ? snapSide(*shapeB, p, snapB) : p; };
    *fa = snapA_(f);
    *ta = snapB_(t);
    if (!route) return;
    QList<QRectF> near;
    for (const QRectF &o : obstacles)
        if (!o.intersects(A.adjusted(2, 2, -2, -2)) && !o.intersects(B.adjusted(2, 2, -2, -2)) && !A.contains(o) && !B.contains(o))
            near << o.adjusted(3, 3, -3, -3);
    auto score = [&](QPointF fs, QPointF ts, bool preferred) {
        const QPointF p0 = anchorIn(A, fs), p1 = anchorIn(B, ts);
        const QPointF n0 = normalAt(A, fs), n1 = normalAt(B, ts);
        const QList<QPointF> c = course(p0, n0, p1, n1);
        qreal s = hits(c, near) * 100000.0 + pathLength(c);
        const QPointF d = p1 - p0;
        const qreal l = std::max<qreal>(1e-6, len(d));
        if (dot(n0, d / l) < -0.2) s += 260;
        if (dot(n1, -d / l) < -0.2) s += 260;
        if (preferred) s -= 40;
        return s;
    };
    const qreal first = score(*fa, *ta, true);
    if (first < 100000) return;     // already clear of everything
    static const QList<QPointF> all = {{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}};
    qreal best = first;
    for (const QPointF &x : all)
        for (const QPointF &y : all) {
            const QPointF sx = snapA_(x), sy = snapB_(y);
            const qreal sc = score(sx, sy, false);
            if (sc < best) {
                best = sc;
                *fa = sx;
                *ta = sy;
            }
        }
}

QRectF itemExtent(const Item &it)
{
    if (isBoxType(it.e.type)) return it.e.box;
    if (isLinear(it.e.type) && (!it.joinFrom.isEmpty() || !it.joinTo.isEmpty())) return {};
    return QPolygonF(it.e.points).boundingRect();
}

QRectF extentOf(const QList<Item> &items)
{
    QRectF b;
    for (const Item &it : items) {
        const QRectF r = itemExtent(it);
        if (r.isNull()) continue;
        b = b.isNull() ? r : b.united(r);
    }
    return b;
}

void translateItem(Item &it, QPointF by)
{
    if (isBoxType(it.e.type)) it.e.box.translate(by);
    else
        for (QPointF &p : it.e.points) p += by;
}

// An arrow's course on the board (bowed ones too)
QList<QPointF> arrowCourse(const Item &it, const QHash<QString, QRectF> &boxes)
{
    const QRectF A = boxes.value(it.joinFrom), B = boxes.value(it.joinTo);
    const QPointF p0 = anchorIn(A, it.fromAt), p1 = anchorIn(B, it.toAt);
    if (it.e.bend != 0) {
        const QPointF d = p1 - p0;
        const qreal l = std::max<qreal>(1e-6, len(d));
        const QPointF nrm(-d.y() / l, d.x() / l);
        const QPointF mid = (p0 + p1) / 2 + nrm * it.e.bend;
        const QPointF c = 2 * mid - (p0 + p1) / 2;
        QList<QPointF> out;
        for (int i = 0; i <= 16; ++i) {
            const qreal t = i / 16.0, u = 1 - t;
            out << u * u * p0 + 2 * u * t * c + t * t * p1;
        }
        return out;
    }
    return course(p0, normalAt(A, it.fromAt), p1, normalAt(B, it.toAt));
}

// A cluster's title an arrow (or its words) runs through moves to the top-right corner, when that's clear
void moveTitlesOffArrows(QList<Item> &items, const QList<Item> &arrows, const QHash<QString, QRectF> &boxes, const Options &o)
{
    if (arrows.size() > 800) return;
    QList<QList<QPointF>> courses;
    QList<QRectF> labels;
    for (const Item &a : arrows) {
        const QList<QPointF> c = arrowCourse(a, boxes);
        courses << c;
        if (!a.e.text.isEmpty() && !c.isEmpty()) {
            const QSizeF ls = textSize(a.e.text, a.e.fontSize, o, 200);
            const QPointF mid = c.size() == 2 ? (c[0] + c[1]) / 2 : c[c.size() / 2];
            labels << QRectF(mid - QPointF(ls.width() / 2 + 5, ls.height() / 2 + 2), ls + QSizeF(10, 4));
        }
    }
    auto crossed = [&](const QRectF &r) {
        for (const QRectF &l : std::as_const(labels))
            if (l.intersects(r)) return true;
        for (const QList<QPointF> &c : std::as_const(courses))
            for (int i = 1; i < c.size(); ++i)
                if (segmentHits(c[i - 1], c[i], r)) return true;
        return false;
    };
    for (Item &t : items) {
        if (t.e.type != Type::Text || !t.key.endsWith(QLatin1String("/title")) || !boxes.contains(t.groupKey)) continue;
        const QRectF cluster = boxes.value(t.groupKey);
        if (!crossed(t.e.box)) continue;
        QRectF right = t.e.box;
        right.moveRight(cluster.right() - 14);
        if (right.left() > t.e.box.left() + 4 && !crossed(right)) t.e.box = right;
    }
}

// Arrows sharing their two shapes bow apart (far enough for their words);
// arrows leaving or reaching the same side of a box spread along it
void finishArrows(QList<Item> &arrows, const QHash<QString, QRectF> &boxes, const QHash<QString, const Item *> &shapes, const Options &o)
{
    QHash<QString, QList<int>> pairs;
    for (int i = 0; i < arrows.size(); ++i) {
        const Item &it = arrows[i];
        if (it.joinFrom == it.joinTo) continue;
        const QString pk = it.joinFrom < it.joinTo ? it.joinFrom + QLatin1Char('|') + it.joinTo : it.joinTo + QLatin1Char('|') + it.joinFrom;
        pairs[pk] << i;
    }
    QSet<int> paired;
    for (auto p = pairs.begin(); p != pairs.end(); ++p) {
        const QList<int> &idx = p.value();
        if (idx.size() < 2) continue;
        const Item &first = arrows[idx.first()];
        const QPointF d = boxes.value(first.joinTo).center() - boxes.value(first.joinFrom).center();
        const bool vertical = std::abs(d.y()) >= std::abs(d.x());
        qreal across = 0;
        for (int i : idx) {
            paired.insert(i);
            if (arrows[i].e.text.isEmpty()) continue;
            const QSizeF ls = textSize(arrows[i].e.text, arrows[i].e.fontSize, o, 200);
            across = std::max(across, vertical ? ls.width() : ls.height());
        }
        const qreal spacing = std::max<qreal>(40, across + 16);
        const int c = int(idx.size());
        for (int j = 0; j < c; ++j) {
            Item &it = arrows[idx[j]];
            const qreal off = (j - (c - 1) / 2.0) * spacing;
            const bool canonical = it.joinFrom < it.joinTo;
            it.e.bend = canonical ? off : -off;
            if (std::abs(it.e.bend) < 1e-6) it.e.bend = 0;
        }
    }
    // Spread along a side: only for boxes (rounded or not) and clusters
    auto boxLike = [&](const QString &key) {
        const Item *s = shapes.value(key, nullptr);
        if (!s) return true;
        return s->e.type == Type::Rect || s->e.type == Type::Sticky || s->e.type == Type::Text;
    };
    auto sideOf = [](QPointF at) {
        if (at.y() <= 0.01) return 0;
        if (at.x() >= 0.99) return 1;
        if (at.y() >= 0.99) return 2;
        if (at.x() <= 0.01) return 3;
        return -1;
    };
    struct End { int arrow; bool from; qreal along; };
    QHash<QString, QList<End>> sides;
    for (int i = 0; i < arrows.size(); ++i) {
        const Item &it = arrows[i];
        if (it.joinFrom == it.joinTo || paired.contains(i)) continue;
        for (int k = 0; k < 2; ++k) {
            const bool from = k == 0;
            const QString key = from ? it.joinFrom : it.joinTo;
            const int side = sideOf(from ? it.fromAt : it.toAt);
            if (side < 0 || !boxLike(key)) continue;
            const QPointF other = boxes.value(from ? it.joinTo : it.joinFrom).center();
            sides[key + QStringLiteral("#%1").arg(side)] << End{i, from, side % 2 == 0 ? other.x() : other.y()};
        }
    }
    for (auto s = sides.begin(); s != sides.end(); ++s) {
        QList<End> &ends = s.value();
        const int c = int(ends.size());
        if (c < 2) continue;
        std::stable_sort(ends.begin(), ends.end(), [](const End &a, const End &b) { return a.along < b.along; });
        // Never so far along that the board would think the end leaves another side
        const Item &a0 = arrows[ends[0].arrow];
        const QPointF at0 = ends[0].from ? a0.fromAt : a0.toAt;
        const QRectF bx = boxes.value(ends[0].from ? a0.joinFrom : a0.joinTo);
        const bool topBottom = at0.y() <= 0.01 || at0.y() >= 0.99;
        const qreal w = std::max<qreal>(1, bx.width()), h = std::max<qreal>(1, bx.height());
        const qreal maxOff = std::min(0.3, 0.45 * (topBottom ? h / w : w / h));
        const qreal step = std::min(0.25, 2 * maxOff / (c - 1));
        for (int j = 0; j < c; ++j) {
            const qreal f = 0.5 + (j - (c - 1) / 2.0) * step;
            QPointF &at = ends[j].from ? arrows[ends[j].arrow].fromAt : arrows[ends[j].arrow].toAt;
            if (at.y() <= 0.01 || at.y() >= 0.99) at.setX(f);
            else at.setY(f);
        }
    }
}

// Clusters are laid out from the inside out: each one's members (shapes and
// the clusters inside it) as their own layered drawing, then the whole
// cluster as one block in its parent's drawing. Arrows between members of
// different clusters count where their clusters meet. Nothing overlaps.
struct Compound {
    QHash<QString, QRectF> boxes;      // node key → box
    QHash<QString, QRectF> clusters;   // cluster path → rectangle
};

Compound layoutCompound(const Graph &g, const Options &o)
{
    Compound out;
    QHash<QString, const GCluster *> info;
    for (const GCluster &c : g.clusters) info.insert(c.path, &c);
    // Every container, the root ("") too
    QSet<QString> paths;
    paths.insert(QString());
    auto addChain = [&](const QString &p) {
        QString x = p;
        int guard = 0;
        while (!x.isEmpty() && guard++ < 200) {
            paths.insert(x);
            const int slash = int(x.lastIndexOf(QLatin1Char('/')));
            x = slash < 0 ? QString() : x.left(slash);
        }
    };
    for (const GCluster &c : g.clusters) addChain(c.path);
    for (const GNode &n : g.nodes) addChain(n.cluster);
    auto parentOf = [](const QString &p) {
        const int slash = int(p.lastIndexOf(QLatin1Char('/')));
        return slash < 0 ? QString() : p.left(slash);
    };
    // The chain of members from the root down to an end of an arrow
    QHash<QString, QString> clusterOfNode;
    for (const GNode &n : g.nodes) clusterOfNode.insert(n.key, n.cluster);
    auto chainOf = [&](const QString &end) {
        QStringList chain;
        QString p;
        bool isCluster = end.startsWith(QLatin1String("#cl:"));
        if (isCluster) p = end.mid(4);
        else if (clusterOfNode.contains(end)) p = clusterOfNode.value(end);
        else return chain;
        if (!p.isEmpty()) {
            const QStringList segs = p.split(QLatin1Char('/'));
            QString acc;
            for (const QString &sg : segs) {
                acc = acc.isEmpty() ? sg : acc + QLatin1Char('/') + sg;
                chain << QStringLiteral("#cl:") + acc;
            }
        }
        if (!isCluster) chain << end;
        return chain;
    };
    // Each arrow counts in one container: where its two ends part ways
    QHash<QString, QList<Layout::Edge>> edgesIn;
    for (const GEdge &e : g.edges) {
        if (e.layFrom.isEmpty() || e.layTo.isEmpty()) continue;
        const QStringList a = chainOf(e.layFrom), b = chainOf(e.layTo);
        if (a.isEmpty() || b.isEmpty()) continue;
        int i = 0;
        while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
        if (i >= a.size() || i >= b.size()) continue;   // one holds the other
        const QString container = i == 0 ? QString() : a[i - 1].mid(4);
        QSizeF label;
        if (!e.invisible && !e.item.e.text.isEmpty()) label = textSize(e.item.e.text, e.item.e.fontSize, o, 200);
        edgesIn[container] << Layout::Edge{a[i], b[i], label, e.minLen};
    }
    QHash<QString, QList<Layout::Node>> membersOf;
    for (const GNode &n : g.nodes) membersOf[n.cluster] << Layout::Node{n.key, n.size, QString()};
    // Deepest first
    QStringList order(paths.begin(), paths.end());
    std::sort(order.begin(), order.end(), [](const QString &x, const QString &y) {
        const int dx = x.isEmpty() ? -1 : int(x.count(QLatin1Char('/'))), dy = y.isEmpty() ? -1 : int(y.count(QLatin1Char('/')));
        if (dx != dy) return dx > dy;
        return x < y;
    });
    struct Inner {
        QHash<QString, QRectF> boxes;
        QRectF content;
        QPointF offset;     // where the content's top-left goes, inside the cluster
        QSizeF size;
    };
    QHash<QString, Inner> inner;
    for (const QString &c : order) {
        const GCluster *ci = info.value(c, nullptr);
        Layout::Direction dir = g.dir;
        if (ci && ci->dir >= 0) dir = Layout::Direction(ci->dir);
        const QList<Layout::Node> members = membersOf.value(c);
        Inner in;
        if (!members.isEmpty()) {
            const Layout::Result lr = Layout::layered(members, edgesIn.value(c), dir, g.rankGap, g.nodeGap);
            in.boxes = lr.boxes;
            for (const QRectF &b : std::as_const(lr.boxes)) in.content = in.content.isNull() ? b : in.content.united(b);
        }
        if (!c.isEmpty()) {
            const bool region = ci && ci->region;
            const QString title = ci ? ci->title : QString();
            const qreal side = region ? 14 : 20, bottom = region ? 12 : 18;
            const qreal top = region ? 12 : title.isEmpty() ? 18 : textSize(title, kLabel, o).height() + 20;
            const qreal titleW = title.isEmpty() ? 0 : textSize(title, kLabel, o).width() + 32;
            const QSizeF content = in.content.isNull() ? QSizeF(region ? 60 : 120, region ? 30 : 36) : in.content.size();
            const qreal w = std::max(content.width() + 2 * side, titleW);
            in.size = QSizeF(w, content.height() + top + bottom);
            in.offset = QPointF((w - content.width()) / 2, top);
            membersOf[parentOf(c)] << Layout::Node{QStringLiteral("#cl:") + c, in.size, QString()};
        }
        inner.insert(c, in);
    }
    // Then from the outside in, everything gets its place
    std::function<void(const QString &, QPointF)> place = [&](const QString &c, QPointF contentAt) {
        const Inner &in = inner[c];
        const QPointF shift = contentAt - (in.content.isNull() ? QPointF() : in.content.topLeft());
        for (auto i = in.boxes.begin(); i != in.boxes.end(); ++i) {
            const QRectF b = i.value().translated(shift);
            if (i.key().startsWith(QLatin1String("#cl:"))) {
                const QString child = i.key().mid(4);
                out.clusters.insert(child, b);
                if (inner.contains(child)) place(child, b.topLeft() + inner[child].offset);
            } else {
                out.boxes.insert(i.key(), b);
            }
        }
    };
    place(QString(), QPointF(0, 0));
    // Empty clusters inside empty clusters never got a place: none of them are drawn
    return out;
}

// Lays the graph out and adds its items: clusters (outer first), shapes, arrows
Placed emitGraph(Graph &g, Result &r, const Options &o)
{
    Placed out;
    const Compound lay = layoutCompound(g, o);
    const QHash<QString, QRectF> &rects = lay.clusters;
    QList<int> outer;
    for (int i = 0; i < g.clusters.size(); ++i) outer << i;
    std::stable_sort(outer.begin(), outer.end(), [&](int a, int b) { return g.clusters[a].path.count('/') < g.clusters[b].path.count('/'); });
    for (int i : outer) {
        const GCluster &c = g.clusters[i];
        if (!rects.contains(c.path)) continue;
        const QRectF rc = rects[c.path];
        if (c.region) continue;
        Item rect = c.rect;
        rect.e.box = rc;
        out.boxes.insert(rect.key, rc);
        r.items << rect;
        if (!c.title.isEmpty()) {
            Item t = words(c.key + QStringLiteral("/title"), rc.topLeft() + QPointF(14, 8), c.title, o, kLabel);
            t.line = c.titleLine;
            t.labelFrom = c.titleFrom;
            t.labelTo = c.titleTo;
            t.lines = c.titleLines;
            t.groupKey = c.key;
            if (rect.styled && rect.e.stroke != kInk) {
                t.e.stroke = rect.e.stroke;
                t.styled = true;
            }
            r.items << t;
            r.items[r.items.size() - 2].groupKey = c.key;
        }
        // Concurrent regions: dashed dividers between them
        QList<QRectF> regions;
        for (const GCluster &child : g.clusters)
            if (child.region && child.parentPath == c.path && rects.contains(child.path)) regions << rects[child.path];
        std::sort(regions.begin(), regions.end(), [&](const QRectF &a, const QRectF &b) {
            return std::abs(a.center().x() - b.center().x()) > 1 ? a.center().x() < b.center().x() : a.center().y() < b.center().y();
        });
        for (int k = 1; k < regions.size(); ++k) {
            const QRectF &a = regions[k - 1], &b = regions[k];
            Item div;
            if (a.right() <= b.left() + 4) {
                const qreal x = (a.right() + b.left()) / 2;
                div = line(c.key + QStringLiteral("/divider%1").arg(k), QPointF(x, std::min(a.top(), b.top())), QPointF(x, std::max(a.bottom(), b.bottom())), Dash::Dashed);
            } else if (a.bottom() <= b.top() + 4 || b.bottom() <= a.top() + 4) {
                const qreal y = a.bottom() <= b.top() + 4 ? (a.bottom() + b.top()) / 2 : (b.bottom() + a.top()) / 2;
                div = line(c.key + QStringLiteral("/divider%1").arg(k), QPointF(rc.left() + 8, y), QPointF(rc.right() - 8, y), Dash::Dashed);
            } else {
                continue;
            }
            div.groupKey = c.key;
            r.items << div;
        }
    }

    // Shapes
    QHash<QString, const GNode *> byMain;
    for (GNode &n : g.nodes) {
        if (n.hidden || n.items.isEmpty()) continue;
        const QRectF b = lay.boxes.value(n.key);
        for (Item &it : n.items) translateItem(it, b.topLeft());
        out.boxes.insert(n.items[0].key, n.items[0].e.box);
        out.obstacles << n.items[0].e.box;
        byMain.insert(n.items[0].key, &n);
        for (const Item &it : n.items) r.items << it;
    }

    // Arrows: around other shapes, clusters and the titles of clusters they don't enter
    QList<QRectF> avoidAll = out.obstacles;
    QList<QPair<QRectF, QRectF>> titles;   // a cluster's title, and the cluster
    QHash<QString, const Item *> shapeOf;
    for (const Item &it : std::as_const(r.items)) {
        if (it.e.type == Type::Rect && out.boxes.contains(it.key) && !byMain.contains(it.key)) avoidAll << it.e.box;
        if (it.e.type == Type::Text && it.key.endsWith(QLatin1String("/title")) && !it.groupKey.isEmpty() && out.boxes.contains(it.groupKey))
            titles << qMakePair(it.e.box, out.boxes.value(it.groupKey));
        shapeOf.insert(it.key, &it);
    }
    const bool route = g.nodes.size() <= 400 && g.edges.size() <= 800;
    QList<Item> arrows;
    for (const GEdge &e : g.edges) {
        if (e.invisible) continue;
        Item it = e.item;
        if (!out.boxes.contains(it.joinFrom) || !out.boxes.contains(it.joinTo)) continue;
        const QRectF A = out.boxes.value(it.joinFrom), B = out.boxes.value(it.joinTo);
        const GNode *na = byMain.value(it.joinFrom), *nb = byMain.value(it.joinTo);
        const Item *sa = na ? &na->items[0] : nullptr, *sb = nb ? &nb->items[0] : nullptr;
        if (it.joinFrom == it.joinTo) {
            it.fromAt = sa ? snapSide(*sa, QPointF(1, 0.5), na->snap) : QPointF(1, 0.5);
            it.toAt = sa ? snapSide(*sa, QPointF(0.5, 0), na->snap) : QPointF(0.5, 0);
            it.e.bend = 38;
        } else {
            QList<QRectF> avoid;
            if (route) {
                avoid = avoidAll;
                for (const auto &t : std::as_const(titles))
                    if (!t.second.intersects(A) && !t.second.intersects(B)) avoid << t.first;
            }
            chooseSides(A, sa, na && na->snap, B, sb, nb && nb->snap, g.dir, avoid, route, &it.fromAt, &it.toAt);
        }
        arrows << it;
    }
    finishArrows(arrows, out.boxes, shapeOf, o);
    moveTitlesOffArrows(r.items, arrows, out.boxes, o);
    r.items << arrows;
    out.bounds = extentOf(r.items);
    return out;
}

// Where a free thing (a note) can sit beside a box without covering anything
QRectF besideFree(const QRectF &anchor, QSizeF size, bool right, const QList<QRectF> &taken)
{
    QRectF r(QPointF(right ? anchor.right() + 40 : anchor.left() - 40 - size.width(), anchor.center().y() - size.height() / 2), size);
    for (int guard = 0; guard < 400; ++guard) {
        bool moved = false;
        for (const QRectF &t : taken) {
            if (!r.intersects(t.adjusted(-12, -12, 12, 12))) continue;
            if (right) r.moveLeft(t.right() + 24);
            else r.moveRight(t.left() - 24);
            moved = true;
        }
        if (!moved) break;
    }
    return r;
}

// The front matter's title line (for renaming it on the board)
void frontMatterTitle(const Source &s, int *line, int *from, int *to)
{
    *line = -1;
    *from = *to = -1;
    for (int i = 0; i < s.count() && (s.header < 0 || i < s.header); ++i) {
        const QString &l = s.lines[i];
        const int at = int(l.indexOf(QLatin1String("title:")));
        if (at < 0 || !l.left(at).trimmed().isEmpty()) continue;
        int a = skipSpaces(l, at + 6), b = int(l.size());
        while (b > a && l[b - 1].isSpace()) --b;
        *line = i + 1;
        *from = a;
        *to = b;
        return;
    }
}

// A title above the drawing
void addTitle(Result &r, const QString &title, int line, int from, int to, const Options &o)
{
    if (title.isEmpty()) return;
    const QRectF b = extentOf(r.items);
    const QSizeF ts = textSize(title, kTitle, o);
    Item t = words(QStringLiteral("title"), QPointF(b.isNull() ? 0 : b.left(), (b.isNull() ? 0 : b.top()) - ts.height() - 28), title, o, kTitle);
    t.line = line;
    t.labelFrom = from;
    t.labelTo = to;
    if (line > 0) t.lines = {line};
    r.items << t;
    r.title = title;
}

void titleFromSource(const Source &s, Result &r, const Options &o, const Words &stated, int statedLine)
{
    if (!stated.text.isEmpty()) {
        addTitle(r, cleanLabel(stated.text), statedLine, stated.from, stated.to, o);
        return;
    }
    if (s.title.isEmpty()) return;
    int line, from, to;
    frontMatterTitle(s, &line, &from, &to);
    addTitle(r, s.title, line, from, to, o);
}

// Words wrapped to a width (new lines where the board would wrap them)
QString wrapText(const QString &textIn, qreal fontSize, const Options &o, qreal maxW)
{
    const QString text = textIn.left(1200);
    QStringList out;
    for (const QString &para : text.split(QLatin1Char('\n'))) {
        const QStringList ws = para.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        QString cur;
        for (const QString &w : ws) {
            const QString cand = cur.isEmpty() ? w : cur + QLatin1Char(' ') + w;
            if (!cur.isEmpty() && textSize(cand, fontSize, o).width() > maxW) {
                out << cur;
                cur = w;
            } else {
                cur = cand;
            }
        }
        out << cur;
        if (out.size() > 30) break;
    }
    return out.join(QLatin1Char('\n'));
}

// A box with rows of words (and dividers) stacked inside it
struct Row {
    QString part;            // the words' key: <box key>/<part>
    QString text;
    qreal size = kSmall;
    bool centred = true;
    bool divider = false;
    qreal gapBefore = 2;
    int line = -1, from = -1, to = -1;
};

// [0] the box, then its rows; boxes relative to the node's top-left.
// `top` leaves room above the box (a person's head).
QList<Item> stacked(Item shape, const QList<Row> &rows, const Options &o, qreal minW, qreal padX, qreal padTop, qreal padBottom,
                    QSizeF *outSize, qreal top = 0)
{
    qreal w = minW;
    QList<QSizeF> sizes;
    for (const Row &r : rows) {
        const QSizeF sz = r.divider ? QSizeF() : textSize(r.text, r.size, o);
        sizes << sz;
        if (!r.divider) w = std::max(w, sz.width() + 2 * padX);
    }
    QList<Item> parts;
    qreal y = padTop;
    for (int i = 0; i < rows.size(); ++i) {
        const Row &row = rows[i];
        if (i) y += row.gapBefore;
        if (row.divider) {
            y += 4;
            Item d = line(shape.key + QLatin1Char('/') + row.part, QPointF(0, top + y), QPointF(w, top + y));
            d.e.width = 1.5;
            parts << d;
            y += 8;
            continue;
        }
        const qreal x = row.centred ? (w - sizes[i].width()) / 2 : padX;
        Item t = words(shape.key + QLatin1Char('/') + row.part, QPointF(x, top + y), row.text, o, row.size);
        t.line = row.line;
        t.labelFrom = row.from;
        t.labelTo = row.to;
        if (row.line > 0) t.lines = {row.line};
        parts << t;
        y += sizes[i].height();
    }
    const qreal h = y + padBottom;
    shape.e.box = QRectF(0, top, w, h);
    *outSize = QSizeF(w, h + top);
    QList<Item> out{shape};
    out << parts;
    for (Item &it : out) it.groupKey = shape.key;
    return out;
}

qreal rowsHeight(const QList<Row> &rows, const Options &o)
{
    qreal y = 0;
    for (int i = 0; i < rows.size(); ++i) {
        if (i) y += rows[i].gapBefore;
        y += rows[i].divider ? 12 : textSize(rows[i].text, rows[i].size, o).height();
    }
    return y;
}

// Keys are unique: a repeat gets a number
void uniqueKeys(QList<Item> &items)
{
    QSet<QString> seen;
    for (Item &it : items) {
        if (!seen.contains(it.key)) {
            seen.insert(it.key);
            continue;
        }
        int k = 2;
        while (seen.contains(it.key + QStringLiteral("~%1").arg(k))) ++k;
        it.key += QStringLiteral("~%1").arg(k);
        seen.insert(it.key);
    }
}

// ---- links between shapes (flowcharts and block diagrams) -----------------------------------

struct Link {
    bool found = false;
    int end = 0;                // just after the link (and its |label|)
    QChar startMark, endMark;   // < > x o
    enum Kind { Solid, Dotted, Thick, Invisible } kind = Solid;
    int length = 1;
    QString label;
    int labelFrom = -1, labelTo = -1;   // in the statement
    QString edgeId;                     // e1@--> (its settings, e1@{ … }, aren't drawn)
    QString error;
    int errorAt = -1, errorLen = 0;
};

bool markChar(QChar c) { return c == QLatin1Char('x') || c == QLatin1Char('o'); }

// Reads a link at `p` (spaces already skipped): --> --- -.-> ==> ~~~ --o --x <--> -- text --> -->|text|
Link readLink(const QString &t, int p)
{
    Link k;
    const int n = int(t.size());
    // An edge id (e1@-->) is left out
    {
        int q = p;
        while (q < n && wordChar(t[q])) ++q;
        if (q > p && q + 1 < n && t[q] == QLatin1Char('@') && QStringLiteral("-=.~<ox").contains(t[q + 1])) {
            k.edgeId = t.mid(p, q - p);
            p = q + 1;
        }
    }
    const int start = p;
    if (p + 1 < n && (t[p] == QLatin1Char('<') || markChar(t[p])) && (t[p + 1] == QLatin1Char('-') || t[p + 1] == QLatin1Char('='))) {
        k.startMark = t[p];
        ++p;
    }
    if (p >= n) return k;
    const QChar c = t[p];
    auto afterLabel = [&](int q) {
        // -->|label|
        int r = skipSpaces(t, q);
        if (r < n && t[r] == QLatin1Char('|')) {
            int from = skipSpaces(t, r + 1);
            if (from < n && t[from] == QLatin1Char('"')) {
                const int endQuote = int(t.indexOf(QLatin1Char('"'), from + 1));
                if (endQuote > 0) from = endQuote + 1;
            } else {
                from = r + 1;
            }
            const int close = int(t.indexOf(QLatin1Char('|'), from));
            if (close < 0) {
                k.error = tr("The label starts with | but never ends. Add a | after it: -->|yes| next");
                k.errorAt = r;
                k.errorLen = n - r;
                return n;
            }
            int a = skipSpaces(t, r + 1), b = close;
            while (b > a && t[b - 1].isSpace()) --b;
            k.label = cleanLabel(t.mid(a, b - a));
            k.labelFrom = a;
            k.labelTo = b;
            return close + 1;
        }
        return q;
    };
    if (c == QLatin1Char('~')) {
        int q = p;
        while (q < n && t[q] == QLatin1Char('~')) ++q;
        if (q - p < 3) return k;
        k.found = true;
        k.kind = Link::Invisible;
        k.length = std::min(q - p - 2, 8);
        k.end = afterLabel(q);
        return k;
    }
    if (c != QLatin1Char('-') && c != QLatin1Char('=')) return k;
    int q = p;
    while (q < n && t[q] == c) ++q;
    const int count = q - p;
    k.found = true;
    k.kind = c == QLatin1Char('=') ? Link::Thick : Link::Solid;
    // Dotted: -.- -.-> -..-> and -. text .->
    if (c == QLatin1Char('-') && q < n && t[q] == QLatin1Char('.')) {
        k.kind = Link::Dotted;
        int r = q;
        while (r < n && t[r] == QLatin1Char('.')) ++r;
        if (r < n && t[r] == QLatin1Char('-')) {
            k.length = std::min(r - q, 8);
            ++r;
            if (r < n && t[r] == QLatin1Char('>')) k.endMark = t[r++];
            else if (r < n && markChar(t[r]) && (r + 1 >= n || !wordChar(t[r + 1]))) k.endMark = t[r++];
            k.end = afterLabel(r);
            return k;
        }
        // -. words .->
        const int close = int(t.indexOf(QLatin1String(".-"), r));
        if (close < 0) {
            k.error = tr("The arrow’s words never end. Finish them with .->, like: a -. maybe .-> b");
            k.errorAt = start;
            k.errorLen = n - start;
            return k;
        }
        int a = skipSpaces(t, r), b = close;
        while (b > a && t[b - 1].isSpace()) --b;
        k.label = cleanLabel(t.mid(a, b - a));
        k.labelFrom = a;
        k.labelTo = b;
        int e = close + 2;
        while (e < n && t[e] == QLatin1Char('-')) ++e;
        if (e < n && t[e] == QLatin1Char('>')) k.endMark = t[e++];
        else if (e < n && markChar(t[e]) && (e + 1 >= n || !wordChar(t[e + 1]))) k.endMark = t[e++];
        k.end = e;
        return k;
    }
    if (q < n && t[q] == QLatin1Char('>')) {
        k.endMark = t[q];
        k.length = std::clamp(count - 1, 1, 8);
        k.end = afterLabel(q + 1);
        return k;
    }
    if (q < n && markChar(t[q]) && count >= 2 && (q + 1 >= n || !wordChar(t[q + 1]))) {
        k.endMark = t[q];
        k.length = std::clamp(count - 1, 1, 8);
        k.end = afterLabel(q + 1);
        return k;
    }
    if (count >= 3) {
        k.length = std::clamp(count - 2, 1, 8);
        k.end = afterLabel(q);
        return k;
    }
    if (count == 2) {
        // -- words --> / == words ==>
        const QString two = QString(2, c);
        int close = int(t.indexOf(two, q));
        if (close < 0) {
            k.error = c == QLatin1Char('=') ? tr("The arrow’s words never end. Finish them with ==>, like: a == yes ==> b")
                                            : tr("The arrow’s words never end. Finish them with -->, like: a -- yes --> b");
            k.errorAt = start;
            k.errorLen = n - start;
            return k;
        }
        int a = skipSpaces(t, q), b = close;
        while (b > a && t[b - 1].isSpace()) --b;
        k.label = cleanLabel(t.mid(a, b - a));
        k.labelFrom = a;
        k.labelTo = b;
        int e = close;
        while (e < n && t[e] == c) ++e;
        const int run = e - close;
        if (e < n && t[e] == QLatin1Char('>')) {
            k.endMark = t[e++];
            k.length = std::clamp(run - 1, 1, 8);
        } else if (e < n && markChar(t[e]) && (e + 1 >= n || !wordChar(t[e + 1]))) {
            k.endMark = t[e++];
            k.length = std::clamp(run - 1, 1, 8);
        } else {
            k.length = std::clamp(run - 2, 1, 8);
        }
        k.end = e;
        return k;
    }
    // A single - or =
    k.found = false;
    k.error = tr("An arrow needs at least two dashes, like: a --> b");
    k.errorAt = start;
    k.errorLen = q - start;
    return k;
}

// An arrow item for a link
Item linkItem(const QString &key, const QString &from, const QString &to, const Link &k)
{
    auto head = [](QChar m) -> QString {
        if (m == QLatin1Char('>') || m == QLatin1Char('<')) return QStringLiteral("arrow");
        if (m == QLatin1Char('x')) return QStringLiteral("cross");
        if (m == QLatin1Char('o')) return QStringLiteral("circleFilled");
        return {};
    };
    const QString hs = head(k.startMark), he = head(k.endMark);
    Item it = arrow(key, from, to, k.label, !(hs.isEmpty() && he.isEmpty()));
    if (hs == QLatin1String("arrow") && he == QLatin1String("arrow")) it.e.ends = Ends::Both;
    else if (!(hs.isEmpty() && he == QLatin1String("arrow")) && !(hs.isEmpty() && he.isEmpty())) {
        it.e.headStart = hs.isEmpty() ? QStringLiteral("none") : hs;
        it.e.headEnd = he.isEmpty() ? QStringLiteral("none") : he;
    }
    if (k.kind == Link::Dotted) it.e.dash = Dash::Dotted;
    if (k.kind == Link::Thick) it.e.width = 3.5;
    return it;
}

// ---- a shape written in flowchart style: id, id[text], id(text), id{text}, id@{ … } -----------------

struct NodeRef {
    QString id;
    bool hasShape = false;
    Shape shape = Shape::Rect;
    QString label;
    int labelFrom = -1, labelTo = -1;     // in the statement
    QString cls;                          // :::name
    int start = 0, end = 0;
    QString error;
    int errorAt = -1, errorLen = 0;
    QString warning;                      // @{ icon: … } and the like
};

struct Opener {
    const char *open;
    const char *close;
    const char *close2;   // the other closer ([/ … \] and [\ … /]), or nullptr
    Shape shape, shape2;
};

const QList<Opener> &openers()
{
    static const QList<Opener> o = {
        {"(((", ")))", nullptr, Shape::DoubleCircle, Shape::DoubleCircle},
        {"((", "))", nullptr, Shape::Circle, Shape::Circle},
        {"([", "])", nullptr, Shape::Stadium, Shape::Stadium},
        {"[[", "]]", nullptr, Shape::Subroutine, Shape::Subroutine},
        {"[(", ")]", nullptr, Shape::Cylinder, Shape::Cylinder},
        {"[/", "/]", "\\]", Shape::LeanRight, Shape::TrapBottom},
        {"[\\", "\\]", "/]", Shape::LeanLeft, Shape::TrapTop},
        {"{{", "}}", nullptr, Shape::Hexagon, Shape::Hexagon},
        {"[", "]", nullptr, Shape::Rect, Shape::Rect},
        {"(", ")", nullptr, Shape::Round, Shape::Round},
        {"{", "}", nullptr, Shape::Diamond, Shape::Diamond},
        {">", "]", nullptr, Shape::Flag, Shape::Flag},
    };
    return o;
}

// Reads `@{ shape: …, label: "…" }` starting at the {
bool readAtShape(const QString &t, int p, NodeRef &r)
{
    const int n = int(t.size());
    bool quoted = false;
    int close = -1;
    for (int i = p + 1; i < n; ++i) {
        if (t[i] == QLatin1Char('"')) quoted = !quoted;
        else if (!quoted && t[i] == QLatin1Char('}')) { close = i; break; }
    }
    if (close < 0) {
        r.error = tr("The shape’s @{ never closes. Add a } after it, like: a@{ shape: rounded, label: \"Build\" }");
        r.errorAt = p - 1;
        r.errorLen = n - p + 1;
        return false;
    }
    r.hasShape = true;
    // key: value pairs, split at commas outside quotes
    int i = p + 1;
    while (i < close) {
        int e = i;
        bool q = false;
        while (e < close && (q || t[e] != QLatin1Char(','))) {
            if (t[e] == QLatin1Char('"')) q = !q;
            ++e;
        }
        const QString pair = t.mid(i, e - i);
        const int colon = int(pair.indexOf(QLatin1Char(':')));
        if (colon > 0) {
            const QString key = pair.left(colon).trimmed().toLower();
            int a = skipSpaces(t, i + colon + 1), b = e;
            while (b > a && t[b - 1].isSpace()) --b;
            const QString value = t.mid(a, b - a);
            if (key == QLatin1String("shape")) {
                Shape sh;
                if (shapeFromName(cleanLabel(value), &sh)) r.shape = sh;
                else r.warning = tr("Skipped: Whiteboard doesn’t know the shape “%1”, so it’s drawn as a box.").arg(cleanLabel(value));
            } else if (key == QLatin1String("label")) {
                r.label = cleanLabel(value);
                r.labelFrom = a;
                r.labelTo = b;
            } else if (key == QLatin1String("icon") || key == QLatin1String("img") || key == QLatin1String("image")) {
                r.warning = tr("Skipped: icons and pictures in shapes aren’t drawn; the shape keeps its words.");
            }
        }
        i = e + 1;
    }
    r.end = close + 1;
    return true;
}

// Reads a shape reference at `p`; returns false when there's none (or an error)
bool readNodeRef(const QString &t, int p, NodeRef &r, bool allowSpaceBeforeShape = true)
{
    const int n = int(t.size());
    r = NodeRef();
    r.start = p;
    const int e = idEnd(t, p);
    if (e == p) return false;
    r.id = t.mid(p, e - p);
    r.end = e;
    int q = e;
    if (q + 1 < n && t[q] == QLatin1Char('@') && t[q + 1] == QLatin1Char('{')) {
        if (!readAtShape(t, q + 1, r)) return false;
        q = r.end;
    } else {
        int s = q;
        if (allowSpaceBeforeShape) {
            const int sp = skipSpaces(t, q);
            // `a [text]` is read like `a[text]` (never `a > b`)
            if (sp > q && sp < n && t[sp] != QLatin1Char('>') && (t[sp] == QLatin1Char('[') || t[sp] == QLatin1Char('(') || t[sp] == QLatin1Char('{')))
                s = sp;
        }
        for (const Opener &op : openers()) {
            const QString open = QString::fromLatin1(op.open);
            if (t.mid(s, open.size()) != open) continue;
            // `>` only right after the id
            if (open == QLatin1String(">") && s != e) break;
            const int inner = s + int(open.size());
            const QString close = QString::fromLatin1(op.close);
            const QString close2 = op.close2 ? QString::fromLatin1(op.close2) : QString();
            int a = skipSpaces(t, inner);
            int closeAt = -1;
            bool second = false;
            int searchFrom = a;
            if (a < n && t[a] == QLatin1Char('"')) {
                const int endQuote = int(t.indexOf(QLatin1Char('"'), a + 1));
                if (endQuote < 0) {
                    r.error = tr("The words start with \" but never end. Add a \" after them, like: a[\"Build images\"]");
                    r.errorAt = a;
                    r.errorLen = n - a;
                    return false;
                }
                searchFrom = endQuote + 1;
            }
            const int c1 = int(t.indexOf(close, searchFrom));
            const int c2 = close2.isEmpty() ? -1 : int(t.indexOf(close2, searchFrom));
            if (c1 >= 0 && (c2 < 0 || c1 <= c2)) closeAt = c1;
            else if (c2 >= 0) {
                closeAt = c2;
                second = true;
            }
            if (closeAt < 0) {
                r.error = tr("The shape’s words start with %1 but never end. Add %2 after them, like: %3%1Build images%2")
                              .arg(open, close, r.id);
                r.errorAt = s;
                r.errorLen = n - s;
                return false;
            }
            int b = closeAt;
            while (b > a && t[b - 1].isSpace()) --b;
            r.hasShape = true;
            r.shape = second ? op.shape2 : op.shape;
            r.label = cleanLabel(t.mid(a, b - a));
            r.labelFrom = a;
            r.labelTo = b;
            q = closeAt + int((second ? close2 : close).size());
            break;
        }
    }
    // :::class
    if (q + 3 <= n && t.mid(q, 3) == QLatin1String(":::")) {
        int c = q + 3;
        while (c < n && (wordChar(t[c]) || t[c] == QLatin1Char('-'))) ++c;
        r.cls = t.mid(q + 3, c - q - 3);
        q = c;
    }
    r.end = q;
    return true;
}

// ---- flowcharts -----------------------------------------------------------------------------

struct FNode {
    QString id;
    Shape shape = Shape::Rect;
    QString label;
    bool hasShape = false;
    int line = -1, labelFrom = -1, labelTo = -1;
    QList<int> lines;
    int sub = -1;           // the subgraph that holds it
};

struct FSub {
    QString id, title;
    int line = -1, titleFrom = -1, titleTo = -1;
    QList<int> lines;
    int parent = -1;
    QStringList mentions;   // ids mentioned inside it (not in an inner one)
    QString path;
    int dir = -1;
};

struct FEdge {
    QString from, to;
    Link link;
    int line = -1;
    int labelFrom = -1, labelTo = -1;
    Css css;
};
}

Result readFlowchart(const Source &s, const Options &o)
{
    Result r;
    Graph g;
    QList<FNode> nodes;
    QHash<QString, int> nodeIndex;
    QList<FSub> subs;
    QHash<QString, int> subIndex;
    QList<int> open;
    QList<FEdge> edges;
    Styles styles;
    QHash<QString, QList<int>> linkStyles;   // "0" / "default" → lines (applied at the end)
    QList<QPair<QString, Css>> linkCss;
    QSet<QString> edgeIds;
    bool capped = false;
    int overDepth = 0;   // subgraphs opened past the deepest drawn

    // The header: flowchart TD (and maybe statements after a ;)
    QList<Stmt> stmts;
    if (s.header >= 0) {
        const QString &h = s.code[s.header];
        int p = skipSpaces(h, 0);
        const int kw = p;
        while (p < h.size() && (wordChar(h[p]) || h[p] == QLatin1Char('-'))) ++p;
        Q_UNUSED(kw);
        int d = skipSpaces(h, p);
        int de = d;
        while (de < h.size() && h[de].isLetter()) ++de;
        const QString dirWord = h.mid(d, de - d);
        if (!dirWord.isEmpty()) {
            const QString u = dirWord.toUpper();
            if (u == QLatin1String("TD") || u == QLatin1String("TB") || u == QLatin1String("BT") || u == QLatin1String("LR") || u == QLatin1String("RL")) {
                g.dir = Layout::directionFrom(u);
                p = de;
            }
        }
        const QString rest = h.mid(p);
        const int semi = int(rest.indexOf(QLatin1Char(';')));
        if (semi >= 0) {
            QString shifted = QString(p + semi + 1, QLatin1Char(' ')) + h.mid(p + semi + 1);
            stmts << splitLine(shifted, s.header + 1, true);
        } else if (!rest.trimmed().isEmpty()) {
            const int at = skipSpaces(h, p);
            r.diagnostics << problem(s.header + 1, at, int(h.size()) - at,
                                     tr("The direction can be TB, TD, BT, LR or RL, like: flowchart LR"));
        }
    }
    for (int i = s.header + 1; i < s.count() && i >= 1; ++i) {
        if (skipAccessibility(s, i)) continue;
        QString code = s.code[i];
        // Words in quotes ("`…`" markdown) and a shape's @{ … } can run over several lines: joined into one statement
        auto openState = [](const QString &l, bool &quoted, int &depth) {
            for (int k = 0; k < l.size(); ++k) {
                const QChar c = l[k];
                if (c == QLatin1Char('"')) quoted = !quoted;
                else if (!quoted && c == QLatin1Char('{') && k > 0 && l[k - 1] == QLatin1Char('@')) ++depth;
                else if (!quoted && c == QLatin1Char('}') && depth > 0) --depth;
            }
        };
        bool quoted = false;
        int depth = 0;
        openState(code, quoted, depth);
        if (quoted || depth > 0) {
            const int firstLen = int(code.size());
            int j = i;
            while ((quoted || depth > 0) && j + 1 < s.count() && j - i < 40) {
                ++j;
                code += (quoted ? QLatin1Char('\n') : QLatin1Char(',')) + s.code[j];
                openState(s.code[j], quoted, depth);
            }
            if (!quoted && depth == 0) {
                QList<Stmt> joined = splitLine(code, i + 1, true);
                for (Stmt &st : joined) st.firstLen = std::max(0, firstLen - st.col);
                stmts << joined;
                i = j;
                continue;
            }
            code = s.code[i];   // never closed: read alone (and reported)
        }
        stmts << splitLine(code, i + 1, true);
    }

    auto at = [&](const Stmt &st, int p) { return st.col + p; };
    auto labelCols = [&](const Stmt &st, int from, int to, int *a, int *b) {
        if (from < 0 || (st.firstLen >= 0 && to > st.firstLen)) {
            *a = *b = -1;
            return;
        }
        *a = st.col + from;
        *b = st.col + to;
    };
    auto mention = [&](const QString &id, int line) -> int {
        int idx = nodeIndex.value(id, -1);
        if (idx < 0) {
            if (nodes.size() >= kMaxNodes) {
                capped = true;
                return -1;
            }
            FNode n;
            n.id = id;
            n.line = line;
            idx = int(nodes.size());
            nodes << n;
            nodeIndex.insert(id, idx);
        }
        FNode &n = nodes[idx];
        if (n.lines.isEmpty() || n.lines.last() != line) n.lines << line;
        if (!open.isEmpty()) subs[open.last()].mentions << id;
        return idx;
    };
    auto takeRef = [&](const Stmt &st, const NodeRef &ref) {
        const int idx = mention(ref.id, st.line);
        if (idx < 0) return;
        FNode &n = nodes[idx];
        if (ref.hasShape) {
            n.hasShape = true;
            n.shape = ref.shape;
            n.label = ref.label;
            n.line = st.line;
            labelCols(st, ref.labelFrom, ref.labelTo, &n.labelFrom, &n.labelTo);
        }
        if (!ref.cls.isEmpty()) styles.addClass(ref.id, ref.cls);
        if (!ref.warning.isEmpty()) r.diagnostics << skipped(st.line, at(st, ref.start), ref.end - ref.start, ref.warning);
    };

    for (const Stmt &st : stmts) {
        if (r.diagnostics.size() > 400) break;
        const QString &t = st.t;
        const QString w = leadingWord(t);
        if (w == QLatin1String("subgraph")) {
            if (open.size() >= kMaxDepth) {
                if (overDepth++ == 0)
                    r.diagnostics << skipped(st.line, st.col, int(t.size()), tr("Skipped: subgraphs more than %1 deep are drawn inside the %1th.").arg(kMaxDepth));
                continue;
            }
            FSub sg;
            sg.line = st.line;
            sg.lines << st.line;
            sg.parent = open.isEmpty() ? -1 : open.last();
            int p = skipSpaces(t, int(w.size()));
            const int n = int(t.size());
            if (p >= n) {
                sg.id = QStringLiteral("subGraph%1").arg(subs.size());
            } else if (t[p] == QLatin1Char('"')) {
                const int close = int(t.indexOf(QLatin1Char('"'), p + 1));
                if (close < 0) {
                    r.diagnostics << problem(st.line, at(st, p), n - p, tr("The title starts with \" but never ends. Add a \" after it, like: subgraph \"Build\""));
                    continue;
                }
                sg.title = cleanLabel(t.mid(p, close + 1 - p));
                sg.id = sg.title;
                labelCols(st, p, close + 1, &sg.titleFrom, &sg.titleTo);
            } else {
                const int e = idEnd(t, p);
                const int b = skipSpaces(t, e);
                if (e > p && b < n && t[b] == QLatin1Char('[')) {
                    sg.id = t.mid(p, e - p);
                    const int close = int(t.lastIndexOf(QLatin1Char(']')));
                    if (close <= b) {
                        r.diagnostics << problem(st.line, at(st, b), n - b, tr("The title starts with [ but never ends. Add ] after it, like: subgraph build [Build]"));
                        continue;
                    }
                    int a = skipSpaces(t, b + 1), z = close;
                    while (z > a && t[z - 1].isSpace()) --z;
                    sg.title = cleanLabel(t.mid(a, z - a));
                    labelCols(st, a, z, &sg.titleFrom, &sg.titleTo);
                } else {
                    sg.title = cleanLabel(t.mid(p));
                    sg.id = e == n ? t.mid(p, e - p) : sg.title;
                    labelCols(st, p, n, &sg.titleFrom, &sg.titleTo);
                }
            }
            if (subIndex.contains(sg.id)) sg.id += QStringLiteral("~%1").arg(subs.size());
            subIndex.insert(sg.id, int(subs.size()));
            if (!open.isEmpty()) subs[open.last()].mentions << sg.id;
            open << int(subs.size());
            subs << sg;
            continue;
        }
        if (w == QLatin1String("end") && t.size() == 3) {
            if (overDepth > 0) {
                --overDepth;
                continue;
            }
            if (open.isEmpty()) {
                r.diagnostics << problem(st.line, st.col, 3, tr("There’s no subgraph to end here. Remove this end, or start one with: subgraph name"));
                continue;
            }
            const int idx = open.takeLast();
            subs[idx].lines << st.line;
            for (const QString &id : std::as_const(subs[idx].mentions)) {
                const int ni = nodeIndex.value(id, -1);
                if (ni >= 0 && nodes[ni].sub < 0) nodes[ni].sub = idx;
            }
            continue;
        }
        if (w == QLatin1String("direction")) {
            // A subgraph's own direction (the whole diagram's is in the first line)
            const QString d = t.mid(w.size()).trimmed().toUpper();
            const bool known = d == QLatin1String("TB") || d == QLatin1String("TD") || d == QLatin1String("BT") || d == QLatin1String("LR") || d == QLatin1String("RL");
            if (!known) r.diagnostics << problem(st.line, st.col, int(t.size()), tr("The direction can be TB, TD, BT, LR or RL, like: direction LR"));
            else if (!open.isEmpty()) subs[open.last()].dir = int(Layout::directionFrom(d));
            continue;
        }
        if (w == QLatin1String("click") || w == QLatin1String("href") || w == QLatin1String("call")) {
            r.diagnostics << skipped(st.line, st.col, int(t.size()), linksSkipped());
            continue;
        }
        if (w == QLatin1String("linkStyle")) {
            const int p = skipSpaces(t, int(w.size()));
            int e = p;
            while (e < t.size() && !t[e].isSpace()) ++e;
            const QStringList which = t.mid(p, e - p).split(QLatin1Char(','), Qt::SkipEmptyParts);
            QString spec = t.mid(e).trimmed();
            if (spec.startsWith(QLatin1String("interpolate"))) {
                // curve styles: the board draws its own curves
                const int sp = int(spec.indexOf(QLatin1Char(' ')));
                spec = sp < 0 ? QString() : spec.mid(sp + 1).trimmed();
                const int sp2 = int(spec.indexOf(QLatin1Char(' ')));
                spec = sp2 < 0 && !spec.contains(QLatin1Char(':')) ? QString() : spec;
            }
            const Css c = parseCss(spec);
            warnUnknownCss(r.diagnostics, c, st.line, at(st, e), int(t.size()) - e);
            bool bad = which.isEmpty();
            for (const QString &x : which) {
                bool ok = false;
                x.toInt(&ok);
                if (!ok && x != QLatin1String("default")) bad = true;
            }
            if (bad) {
                r.diagnostics << problem(st.line, at(st, p), e - p, tr("linkStyle needs arrow numbers counted from 0, like: linkStyle 0,2 stroke:#DC2626"));
                continue;
            }
            for (const QString &x : which) {
                linkCss << qMakePair(x, c);
                linkStyles[x] << st.line;
            }
            continue;
        }
        if (styles.read(st, r.diagnostics)) continue;
        // An arrow's own settings: e1@{ animate: true }
        if (!w.isEmpty() && edgeIds.contains(w) && t.mid(w.size()).trimmed().startsWith(QLatin1String("@{"))) {
            r.diagnostics << skipped(st.line, st.col, int(t.size()), tr("Skipped: arrow settings (animation, curve style) aren’t drawn on the board."));
            continue;
        }
        if (w == QLatin1String("title")) {
            r.diagnostics << skipped(st.line, st.col, int(t.size()), tr("Skipped: a flowchart’s title goes in front matter (--- title: … ---)."));
            continue;
        }

        // Shapes and the links between them: a --> b & c -->|yes| d
        const int n = int(t.size());
        int p = 0;
        QList<QString> prev;
        Link pending;
        bool bad = false;
        while (p < n && !bad) {
            p = skipSpaces(t, p);
            if (p >= n) break;
            QList<QString> group;
            while (true) {
                NodeRef ref;
                if (!readNodeRef(t, p, ref)) {
                    if (!ref.error.isEmpty()) r.diagnostics << problem(st.line, at(st, ref.errorAt), ref.errorLen, ref.error);
                    else if (prev.isEmpty() && group.isEmpty())
                        r.diagnostics << problem(st.line, at(st, p), n - p,
                                                 t[p] == QLatin1Char('-') || t[p] == QLatin1Char('=')
                                                     ? tr("An arrow needs a shape before it, like: a --> b")
                                                     : tr("Mermaid doesn’t know what this means. Shapes start with a name, like: a[Build images] --> b"));
                    else
                        r.diagnostics << problem(st.line, at(st, p), n - p, tr("Something should follow here: a shape’s name, like: a --> b"));
                    bad = true;
                    break;
                }
                group << ref.id;
                takeRef(st, ref);
                p = skipSpaces(t, ref.end);
                if (p < n && t[p] == QLatin1Char('&')) {
                    p = skipSpaces(t, p + 1);
                    if (p >= n) {
                        r.diagnostics << problem(st.line, at(st, p - 1), 1, tr("& joins two shapes. Add one after it, like: a & b --> c"));
                        bad = true;
                        break;
                    }
                    continue;
                }
                break;
            }
            if (bad) break;
            if (!prev.isEmpty()) {
                for (const QString &a : prev)
                    for (const QString &b : group) {
                        if (edges.size() >= kMaxEdges) {
                            capped = true;
                            break;
                        }
                        FEdge fe;
                        fe.from = a;
                        fe.to = b;
                        fe.link = pending;
                        fe.line = st.line;
                        labelCols(st, pending.labelFrom, pending.labelTo, &fe.labelFrom, &fe.labelTo);
                        edges << fe;
                    }
            }
            if (p >= n) break;
            const Link k = readLink(t, p);
            if (!k.error.isEmpty()) {
                r.diagnostics << problem(st.line, at(st, k.errorAt), k.errorLen, k.error);
                bad = true;
                break;
            }
            if (!k.found) {
                const int e2 = std::min(n, int(idEnd(t, p) > p ? idEnd(t, p) : p + 1));
                r.diagnostics << problem(st.line, at(st, p), e2 - p,
                                         tr("Mermaid doesn’t know what “%1” means here. Join shapes with an arrow, like: a --> b").arg(t.mid(p, e2 - p)));
                bad = true;
                break;
            }
            if (!k.edgeId.isEmpty()) edgeIds.insert(k.edgeId);
            p = skipSpaces(t, k.end);
            if (p >= n) {
                r.diagnostics << problem(st.line, at(st, k.end > 0 ? k.end - 1 : 0), 1, tr("The arrow has nothing after it. Add a shape, like: a --> b"));
                bad = true;
                break;
            }
            prev = group;
            pending = k;
        }
    }
    for (int idx : std::as_const(open))
        r.diagnostics << problem(subs[idx].line, 0, 0, tr("This subgraph never ends. Add a line with end after its shapes."));
    if (capped) r.diagnostics << skipped(s.header + 1, 0, 0, tr("Only the first %1 shapes and %2 arrows are drawn.").arg(kMaxNodes).arg(kMaxEdges));
    if (!r.ok()) return r;

    // ---- the drawing ----
    // Subgraph paths (for the layout)
    for (int i = 0; i < subs.size(); ++i) {
        QStringList chain;
        int c = i, guard = 0;
        while (c >= 0 && guard++ < kMaxDepth + 2) {
            chain.prepend(QStringLiteral("c%1").arg(c));
            c = subs[c].parent;
        }
        subs[i].path = chain.join(QLatin1Char('/'));
    }
    // A name used both for a subgraph and in arrows (with no shape of its own) is the subgraph
    QSet<QString> isSub;
    for (const FNode &n : nodes)
        if (subIndex.contains(n.id) && !n.hasShape) isSub.insert(n.id);
    auto keyOf = [&](const QString &id) { return isSub.contains(id) ? QStringLiteral("sg:") + id : QStringLiteral("n:") + id; };

    for (const FNode &n : nodes) {
        if (isSub.contains(n.id)) continue;
        const QString label = n.hasShape ? n.label : n.id;
        const QString key = QStringLiteral("n:") + n.id;
        GNode gn;
        gn.key = key;
        gn.cluster = n.sub >= 0 ? subs[n.sub].path : QString();
        gn.size = shapeSize(n.shape, label, o);
        gn.items = shapeItems(n.shape, key, gn.size, label);
        gn.snap = n.shape != Shape::Subroutine;
        Item &main = gn.items[0];
        main.line = n.line;
        main.labelFrom = n.labelFrom;
        main.labelTo = n.labelTo;
        main.lines = n.lines;
        for (int l : styles.linesOf.value(n.id))
            if (!main.lines.contains(l)) main.lines << l;
        const Css c = styles.styleFor(n.id);
        if (c.any())
            for (Item &it : gn.items)
                if (it.key == key || it.e.fillKind != Fill::Solid) applyCss(it, c, it.key == key);
        g.add(gn);
    }
    for (int i = 0; i < subs.size(); ++i) {
        const FSub &sg = subs[i];
        GCluster c;
        c.key = QStringLiteral("sg:") + sg.id;
        c.path = sg.path;
        c.parentPath = sg.parent >= 0 ? subs[sg.parent].path : QString();
        c.rect = box(Type::Rect, c.key, QRectF());
        c.rect.e.round = true;
        c.rect.e.width = 1.5;
        c.rect.line = sg.line;
        c.rect.lines = sg.lines;
        for (int l : styles.linesOf.value(sg.id))
            if (!c.rect.lines.contains(l)) c.rect.lines << l;
        const Css css = styles.styleFor(sg.id);
        if (css.any()) applyCss(c.rect, css);
        c.title = sg.title;
        c.titleLine = sg.line;
        c.titleFrom = sg.titleFrom;
        c.titleTo = sg.titleTo;
        c.titleLines = {sg.line};
        c.dir = sg.dir;
        g.clusters << c;
    }
    auto layoutKey = [&](const QString &id) {
        if (isSub.contains(id)) return QStringLiteral("#cl:") + subs[subIndex.value(id)].path;
        return QStringLiteral("n:") + id;
    };
    // linkStyle by number
    QHash<int, Css> edgeCss;
    Css defaultLink;
    QHash<int, QList<int>> edgeStyleLines;
    for (const auto &pc : std::as_const(linkCss)) {
        if (pc.first == QLatin1String("default")) {
            defaultLink.merge(pc.second);
            continue;
        }
        const int i = pc.first.toInt();
        if (i < 0 || i >= edges.size()) {
            const QList<int> ls = linkStyles.value(pc.first);
            r.diagnostics << skipped(ls.isEmpty() ? s.header + 1 : ls.first(), 0, 0,
                                     tr("Skipped: there’s no arrow number %1 (arrows are counted from 0, in the order they’re written).").arg(i));
            continue;
        }
        Css c = edgeCss.value(i);
        c.merge(pc.second);
        edgeCss.insert(i, c);
        edgeStyleLines[i] << linkStyles.value(pc.first);
    }
    QHash<QString, int> seenPairs;
    for (int i = 0; i < edges.size(); ++i) {
        const FEdge &fe = edges[i];
        const QString pair = fe.from + QLatin1Char('>') + fe.to;
        const int k = seenPairs.value(pair, 0);
        seenPairs.insert(pair, k + 1);
        GEdge ge;
        ge.item = linkItem(QStringLiteral("e:%1#%2").arg(pair).arg(k), keyOf(fe.from), keyOf(fe.to), fe.link);
        ge.item.line = fe.line;
        ge.item.labelFrom = fe.labelFrom;
        ge.item.labelTo = fe.labelTo;
        ge.item.lines = {fe.line};
        Css c = defaultLink;
        c.merge(edgeCss.value(i));
        if (c.any()) applyCss(ge.item, c, false);
        for (int l : edgeStyleLines.value(i))
            if (!ge.item.lines.contains(l)) ge.item.lines << l;
        ge.layFrom = layoutKey(fe.from);
        ge.layTo = layoutKey(fe.to);
        ge.minLen = fe.link.length;
        ge.invisible = fe.link.kind == Link::Invisible;
        g.edges << ge;
    }
    emitGraph(g, r, o);
    titleFromSource(s, r, o, Words(), -1);
    uniqueKeys(r.items);
    int shapes = 0, arrows = 0;
    for (const GNode &n : g.nodes) shapes += n.hidden ? 0 : 1;
    for (const GEdge &e : g.edges) arrows += e.invisible ? 0 : 1;
    QStringList parts;
    if (shapes) parts << counted(shapes, tr("%1 shape"), tr("%1 shapes"));
    if (arrows) parts << counted(arrows, tr("%1 arrow"), tr("%1 arrows"));
    if (!subs.isEmpty()) parts << counted(int(subs.size()), tr("%1 subgraph"), tr("%1 subgraphs"));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateFlowchart()
{
    return QStringLiteral(
        "flowchart TD\n"
        "    %% How a Zirah image ships\n"
        "    start([Start]) --> build[Build images]\n"
        "    build --> test[Test on laptop]\n"
        "    test --> ok{Works?}\n"
        "    ok -->|yes| pub[Publish]\n"
        "    ok -->|no| fix[Fix it]\n"
        "    fix --> build\n"
        "    pub --> notes[Write release notes]\n"
        "    subgraph usb [USB stick]\n"
        "        img[(zirah.img)] -.-> boot((Boot))\n"
        "    end\n"
        "    pub --> img\n"
        "    classDef done fill:#BBF7D0\n"
        "    class pub done\n"
        "    style fix stroke:#DC2626,color:#DC2626\n");
}

// ---- state diagrams ---------------------------------------------------------------------------

namespace
{
struct SState {
    QString id, label;
    int line = -1, labelFrom = -1, labelTo = -1;
    QList<int> lines;
    QStringList descs;
    enum Kind { Normal, Start, End, Fork, Join, Choice } kind = Normal;
    bool composite = false;
    int scope = -1;          // the composite state that holds it
    int region = 0;          // its concurrent region there
    int regions = 1;         // a composite: how many concurrent regions
    int dir = -1;
};

struct STrans {
    int from = -1, to = -1;
    QString label;
    int line = -1, labelFrom = -1, labelTo = -1;
};

struct SNote {
    int state = -1;
    bool right = true;
    QString text;
    int line = -1, textFrom = -1, textTo = -1;
    QList<int> lines;
};

// Where `:` starts a label (never part of :::)
int labelColon(const QString &t, int from)
{
    for (int i = from; i < t.size(); ++i) {
        if (t.mid(i, 3) == QLatin1String(":::")) {
            i += 2;
            continue;
        }
        if (t[i] == QLatin1Char(':')) return i;
    }
    return -1;
}

// "-->" outside quotes
int arrowAt(const QString &t)
{
    bool q = false;
    for (int i = 0; i + 2 < t.size(); ++i) {
        if (t[i] == QLatin1Char('"')) q = !q;
        else if (!q && t[i] == QLatin1Char('-') && t[i + 1] == QLatin1Char('-') && t[i + 2] == QLatin1Char('>')) return i;
    }
    return -1;
}
}

Result readState(const Source &s, const Options &o)
{
    Result r;
    Graph g;
    QList<SState> states;
    QHash<QString, int> byId;
    QList<STrans> trans;
    QList<SNote> notes;
    Styles styles;
    QList<int> scopes;
    bool capped = false;
    int overDepth = 0;

    auto scopeNow = [&]() { return scopes.isEmpty() ? -1 : scopes.last(); };
    auto regionNow = [&]() { return scopes.isEmpty() ? 0 : states[scopes.last()].regions - 1; };
    auto stateFor = [&](const QString &id, int line) -> int {
        int i = byId.value(id, -1);
        if (i < 0) {
            if (states.size() >= kMaxNodes) {
                capped = true;
                return -1;
            }
            SState st;
            st.id = id;
            st.label = id;
            st.line = line;
            st.scope = scopeNow();
            st.region = regionNow();
            i = int(states.size());
            states << st;
            byId.insert(id, i);
        }
        if (states[i].lines.isEmpty() || states[i].lines.last() != line) states[i].lines << line;
        return i;
    };
    auto pseudo = [&](bool start, int line) -> int {
        const int sc = scopeNow();
        QString id = start ? QStringLiteral("[*]start") : QStringLiteral("[*]end");
        if (sc >= 0) {
            id += QLatin1Char('@') + states[sc].id;
            if (regionNow() > 0) id += QStringLiteral("#%1").arg(regionNow());
        }
        const int i = stateFor(id, line);
        if (i >= 0) {
            states[i].kind = start ? SState::Start : SState::End;
            states[i].label.clear();
        }
        return i;
    };
    // One end of a transition: [*] or a state (maybe with :::class); -2 on a mistake
    auto endpoint = [&](const Stmt &st, int a, int b, bool from) -> int {
        while (a < b && st.t[a].isSpace()) ++a;
        while (b > a && st.t[b - 1].isSpace()) --b;
        QString tok = st.t.mid(a, b - a);
        QString cls;
        const int c = int(tok.indexOf(QLatin1String(":::")));
        if (c >= 0) {
            cls = tok.mid(c + 3).trimmed();
            tok = tok.left(c).trimmed();
        }
        if (tok.isEmpty()) {
            r.diagnostics << problem(st.line, st.col + a, std::max(1, b - a),
                                     from ? tr("A transition needs a state before -->, like: Idle --> Busy")
                                          : tr("The arrow has nothing after it. Add a state, like: Idle --> Busy"));
            return -2;
        }
        if (tok == QLatin1String("[*]")) return pseudo(from, st.line);
        if (idEnd(tok, 0) != tok.size()) {
            r.diagnostics << problem(st.line, st.col + a, b - a,
                                     tr("“%1” isn’t a state name. Names are letters, digits and _, like: Idle --> Busy").arg(tok));
            return -2;
        }
        const int i = stateFor(tok, st.line);
        if (!cls.isEmpty()) styles.addClass(tok, cls);
        return i;
    };

    bool inNote = false;
    SNote note;
    QStringList noteText;
    for (int li = s.header + 1; li < s.count() && li >= 1; ++li) {
        if (r.diagnostics.size() > 400) break;
        if (inNote) {
            const QString t = s.code[li].trimmed();
            if (t == QLatin1String("end note")) {
                note.text = noteText.join(QLatin1Char('\n'));
                note.lines << li + 1;
                notes << note;
                inNote = false;
            } else {
                noteText << s.lines[li].trimmed();
                note.lines << li + 1;
            }
            continue;
        }
        if (skipAccessibility(s, li)) continue;
        QString code = s.code[li];
        // A ; at the end is allowed
        {
            int e = int(code.size());
            while (e > 0 && code[e - 1].isSpace()) --e;
            if (e > 0 && code[e - 1] == QLatin1Char(';')) code[e - 1] = QLatin1Char(' ');
        }
        const QList<Stmt> sts = splitLine(code, li + 1, false);
        if (sts.isEmpty()) continue;
        const Stmt &st = sts.first();
        const QString &t = st.t;
        const int n = int(t.size());
        const QString w = leadingWord(t);

        if (t == QLatin1String("}")) {
            if (overDepth > 0) --overDepth;
            else if (scopes.isEmpty()) r.diagnostics << problem(st.line, st.col, 1, tr("There’s no state to close here. Remove this }, or open one with: state Name {"));
            else {
                states[scopes.last()].lines << st.line;
                scopes.removeLast();
            }
            continue;
        }
        if (t == QLatin1String("--")) {
            if (scopes.isEmpty()) r.diagnostics << skipped(st.line, st.col, 2, tr("Skipped: -- splits a composite state into regions; put it inside state Name { … }."));
            else if (states[scopes.last()].regions < 24) {
                states[scopes.last()].regions += 1;
                states[scopes.last()].lines << st.line;
            }
            continue;
        }
        if (w == QLatin1String("direction")) {
            const QString d = t.mid(w.size()).trimmed().toUpper();
            const bool known = d == QLatin1String("TB") || d == QLatin1String("TD") || d == QLatin1String("BT") || d == QLatin1String("LR") || d == QLatin1String("RL");
            if (!known) r.diagnostics << problem(st.line, st.col, n, tr("The direction can be TB, TD, BT, LR or RL, like: direction LR"));
            else if (scopes.isEmpty()) g.dir = Layout::directionFrom(d);
            else states[scopes.last()].dir = int(Layout::directionFrom(d));
            continue;
        }
        if (w == QLatin1String("hide") || w == QLatin1String("scale")) continue;
        if (w == QLatin1String("click") || w == QLatin1String("href")) {
            r.diagnostics << skipped(st.line, st.col, n, linksSkipped());
            continue;
        }
        if (styles.read(st, r.diagnostics)) continue;
        if (w == QLatin1String("note")) {
            int p = skipSpaces(t, 4);
            if (p < n && t[p] == QLatin1Char('"')) {
                r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: a note needs a state to sit by, like: note right of Idle : words"));
                continue;
            }
            const QString side = leadingWord(t.mid(p));
            if (side != QLatin1String("right") && side != QLatin1String("left")) {
                r.diagnostics << problem(st.line, st.col + p, std::max(1, int(side.size())), tr("A note goes right of or left of a state, like: note right of Idle : words"));
                continue;
            }
            p = skipSpaces(t, p + int(side.size()));
            if (!startsWithWord(t.mid(p), QStringLiteral("of"))) {
                r.diagnostics << problem(st.line, st.col + p, n - p, tr("Say which state the note is by, like: note %1 of Idle : words").arg(side));
                continue;
            }
            p = skipSpaces(t, p + 2);
            const int e = idEnd(t, p);
            if (e == p) {
                r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("Say which state the note is by, like: note %1 of Idle : words").arg(side));
                continue;
            }
            note = SNote();
            note.state = stateFor(t.mid(p, e - p), st.line);
            note.right = side == QLatin1String("right");
            note.line = st.line;
            note.lines = {st.line};
            const int colon = labelColon(t, e);
            if (colon >= 0) {
                const Words wd = restAfter(st, colon + 1);
                note.text = cleanLabel(wd.text);
                note.textFrom = wd.from;
                note.textTo = wd.to;
                if (note.state >= 0) notes << note;
            } else {
                inNote = note.state >= 0;
                noteText.clear();
            }
            continue;
        }
        if (w == QLatin1String("state") && n > 5 && t[5].isSpace()) {
            int p = skipSpaces(t, 5);
            QString id, label;
            int lf = -1, lt = -1;
            if (p < n && t[p] == QLatin1Char('"')) {
                const int close = int(t.indexOf(QLatin1Char('"'), p + 1));
                if (close < 0) {
                    r.diagnostics << problem(st.line, st.col + p, n - p, tr("The name starts with \" but never ends. Add a \" after it, like: state \"Waiting for USB\" as waiting"));
                    continue;
                }
                label = cleanLabel(t.mid(p, close + 1 - p));
                lf = st.col + p;
                lt = st.col + close + 1;
                p = skipSpaces(t, close + 1);
                if (!startsWithWord(t.mid(p), QStringLiteral("as"))) {
                    r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("Give the state a short name with as, like: state \"Waiting for USB\" as waiting"));
                    continue;
                }
                p = skipSpaces(t, p + 2);
            }
            const int e = idEnd(t, p);
            if (e == p) {
                r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("state needs a name, like: state Editing"));
                continue;
            }
            id = t.mid(p, e - p);
            const int i = stateFor(id, st.line);
            if (i < 0) continue;
            if (!label.isEmpty()) {
                states[i].label = label;
                states[i].labelFrom = lf;
                states[i].labelTo = lt;
                states[i].line = st.line;
            }
            p = skipSpaces(t, e);
            // state id as "Long name"
            if (label.isEmpty() && startsWithWord(t.mid(p), QStringLiteral("as"))) {
                const int q = skipSpaces(t, p + 2);
                if (q < n && t[q] == QLatin1Char('"')) {
                    const int close = int(t.indexOf(QLatin1Char('"'), q + 1));
                    if (close > q) {
                        states[i].label = cleanLabel(t.mid(q, close + 1 - q));
                        states[i].labelFrom = st.col + q;
                        states[i].labelTo = st.col + close + 1;
                        states[i].line = st.line;
                        p = skipSpaces(t, close + 1);
                    }
                }
            }
            while (p < n) {
                if (t.mid(p, 2) == QLatin1String("<<") || t.mid(p, 2) == QLatin1String("[[")) {
                    const QString close = t.mid(p, 2) == QLatin1String("<<") ? QStringLiteral(">>") : QStringLiteral("]]");
                    const int c = int(t.indexOf(close, p + 2));
                    if (c < 0) {
                        r.diagnostics << problem(st.line, st.col + p, n - p, tr("%1 never ends. Add %2 after it, like: state split <<fork>>").arg(t.mid(p, 2), close));
                        p = n;
                        break;
                    }
                    const QString k = t.mid(p + 2, c - p - 2).trimmed().toLower();
                    if (k == QLatin1String("fork")) states[i].kind = SState::Fork;
                    else if (k == QLatin1String("join")) states[i].kind = SState::Join;
                    else if (k == QLatin1String("choice")) states[i].kind = SState::Choice;
                    else r.diagnostics << skipped(st.line, st.col + p, c + 2 - p, tr("Skipped: Whiteboard draws <<fork>>, <<join>> and <<choice>>; “%1” is drawn as a plain state.").arg(k));
                    p = skipSpaces(t, c + 2);
                } else if (t.mid(p, 3) == QLatin1String(":::")) {
                    int c = p + 3;
                    while (c < n && (wordChar(t[c]) || t[c] == QLatin1Char('-'))) ++c;
                    styles.addClass(id, t.mid(p + 3, c - p - 3));
                    p = skipSpaces(t, c);
                } else if (t[p] == QLatin1Char('{')) {
                    if (scopes.contains(i)) {
                        r.diagnostics << problem(st.line, st.col + p, 1, tr("A state can’t hold itself. Give the inner one another name."));
                        p = n;
                        break;
                    }
                    if (scopes.size() >= kMaxDepth) {
                        if (overDepth++ == 0)
                            r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: states more than %1 deep are drawn inside the %1th.").arg(kMaxDepth));
                        p = skipSpaces(t, p + 1);
                        continue;
                    }
                    states[i].composite = true;
                    scopes << i;
                    p = skipSpaces(t, p + 1);
                } else if (t[p] == QLatin1Char(':')) {
                    states[i].descs << cleanLabel(t.mid(p + 1));
                    p = n;
                } else {
                    r.diagnostics << skipped(st.line, st.col + p, n - p, tr("Skipped: Whiteboard doesn’t know “%1” after a state.").arg(t.mid(p)));
                    p = n;
                }
            }
            continue;
        }
        // Transitions: a --> b : words
        const int arrow = arrowAt(t);
        if (arrow >= 0) {
            const int colon = labelColon(t, arrow + 3);
            const int rightEnd = colon >= 0 ? colon : n;
            const int a = endpoint(st, 0, arrow, true);
            if (a == -2) continue;
            const int b = endpoint(st, arrow + 3, rightEnd, false);
            if (b == -2 || a < 0 || b < 0) continue;
            if (trans.size() >= kMaxEdges) {
                capped = true;
                continue;
            }
            STrans tr_;
            tr_.from = a;
            tr_.to = b;
            tr_.line = st.line;
            if (colon >= 0) {
                const Words wd = restAfter(st, colon + 1);
                tr_.label = cleanLabel(wd.text);
                tr_.labelFrom = wd.from;
                tr_.labelTo = wd.to;
            }
            trans << tr_;
            continue;
        }
        // a : words (a description), or a state on its own
        const int colon = labelColon(t, 0);
        const int idEndAt = idEnd(t, 0);
        if (idEndAt == 0) {
            r.diagnostics << problem(st.line, st.col, n, tr("Mermaid doesn’t know what this means. Write a state, or a transition like: Idle --> Busy"));
            continue;
        }
        const QString id = t.left(idEndAt);
        int rest = skipSpaces(t, idEndAt);
        if (t.mid(rest, 3) == QLatin1String(":::")) {
            int c = rest + 3;
            while (c < n && (wordChar(t[c]) || t[c] == QLatin1Char('-'))) ++c;
            styles.addClass(id, t.mid(rest + 3, c - rest - 3));
            rest = skipSpaces(t, c);
        }
        if (rest >= n) {
            stateFor(id, st.line);
            continue;
        }
        if (colon == rest) {
            const int i = stateFor(id, st.line);
            if (i >= 0 && states[i].descs.size() < 40) states[i].descs << cleanLabel(t.mid(colon + 1));
            continue;
        }
        if (t.mid(rest, 2) == QLatin1String("->") || t.mid(rest, 1) == QLatin1String("-")) {
            r.diagnostics << problem(st.line, st.col + rest, n - rest, tr("A transition is written with -->, like: Idle --> Busy"));
            continue;
        }
        r.diagnostics << problem(st.line, st.col + rest, n - rest, tr("Mermaid doesn’t know what “%1” means here. Write a transition like: Idle --> Busy").arg(t.mid(rest)));
    }
    if (inNote) r.diagnostics << problem(note.line, 0, 0, tr("This note never ends. Add a line with end note after its words."));
    for (int i : std::as_const(scopes)) {
        const int l = states[i].lines.isEmpty() ? s.header + 1 : states[i].lines.first();
        r.diagnostics << problem(l, 0, 0, tr("The state “%1” is opened with { but never closed. Add a line with } after its states.").arg(states[i].id));
    }
    if (capped) r.diagnostics << skipped(s.header + 1, 0, 0, tr("Only the first %1 states and %2 transitions are drawn.").arg(kMaxNodes).arg(kMaxEdges));
    if (!r.ok()) return r;

    // ---- the drawing ----
    // Layout paths: composite states are clusters, their regions clusters inside them
    QHash<int, QString> compPath;
    std::function<QString(int)> containerOf;
    std::function<QString(int)> pathOf = [&](int i) -> QString {
        if (compPath.contains(i)) return compPath.value(i);
        compPath.insert(i, QString());   // guards against loops
        const QString c = containerOf(i);
        const QString p = (c.isEmpty() ? QString() : c + QLatin1Char('/')) + QStringLiteral("s%1").arg(i);
        compPath.insert(i, p);
        return p;
    };
    containerOf = [&](int i) -> QString {
        const int sc = states[i].scope;
        if (sc < 0 || sc == i || !states[sc].composite) return QString();
        const QString p = pathOf(sc);
        if (p.isEmpty()) return QString();
        if (states[sc].regions > 1) return p + QStringLiteral("/r%1").arg(std::min(states[i].region, states[sc].regions - 1));
        return p;
    };
    const bool across = Layout::horizontal(g.dir);
    int shown = 0;
    for (int i = 0; i < states.size(); ++i) {
        const SState &st = states[i];
        const QString key = QStringLiteral("n:") + st.id;
        if (st.composite) {
            const QString p = pathOf(i);
            if (p.isEmpty() || p.count(QLatin1Char('/')) > 2 * kMaxDepth + 4) continue;
            GCluster c;
            c.key = key;
            c.path = p;
            c.parentPath = containerOf(i);
            c.rect = box(Type::Rect, key, QRectF());
            c.rect.e.round = true;
            c.rect.line = st.line;
            c.rect.lines = st.lines;
            c.title = st.label;
            c.titleLine = st.line;
            c.titleFrom = st.labelFrom;
            c.titleTo = st.labelTo;
            c.titleLines = {st.line};
            c.dir = st.dir;
            const Css css = styles.styleFor(st.id);
            if (css.any()) applyCss(c.rect, css);
            for (int l : styles.linesOf.value(st.id))
                if (!c.rect.lines.contains(l)) c.rect.lines << l;
            g.clusters << c;
            for (int k = 0; k < st.regions && st.regions > 1; ++k) {
                GCluster rg;
                rg.key = key + QStringLiteral("/region%1").arg(k);
                rg.path = p + QStringLiteral("/r%1").arg(k);
                rg.parentPath = p;
                rg.region = true;
                rg.dir = st.dir;
                g.clusters << rg;
            }
            ++shown;
            continue;
        }
        GNode gn;
        gn.key = key;
        gn.cluster = containerOf(i);
        switch (st.kind) {
        case SState::Start:
            gn.size = shapeSize(Shape::SmallCircle, QString(), o);
            gn.items = shapeItems(Shape::SmallCircle, key, gn.size, QString());
            break;
        case SState::End:
            gn.size = shapeSize(Shape::FramedCircle, QString(), o);
            gn.items = shapeItems(Shape::FramedCircle, key, gn.size, QString());
            break;
        case SState::Fork:
        case SState::Join:
            gn.size = across ? QSizeF(12, 110) : QSizeF(110, 12);
            gn.items = shapeItems(Shape::Bar, key, gn.size, QString());
            break;
        case SState::Choice:
            gn.size = shapeSize(Shape::Choice, QString(), o);
            gn.items = shapeItems(Shape::Choice, key, gn.size, QString());
            break;
        case SState::Normal:
            if (st.descs.isEmpty()) {
                gn.size = fitLabel(st.label, o, kLabel, QSizeF(110, 46));
                gn.items = shapeItems(Shape::Round, key, gn.size, st.label);
            } else {
                Item shape = box(Type::Rect, key, QRectF());
                shape.e.round = true;
                QList<Row> rows;
                Row name;
                name.part = QStringLiteral("name");
                name.text = st.label;
                name.size = kLabel;
                name.line = st.line;
                name.from = st.labelFrom;
                name.to = st.labelTo;
                rows << name;
                Row div;
                div.part = QStringLiteral("divider");
                div.divider = true;
                rows << div;
                Row d;
                d.part = QStringLiteral("text");
                d.text = wrapText(st.descs.join(QLatin1Char('\n')), kSmall, o, 260);
                d.centred = false;
                rows << d;
                gn.items = stacked(shape, rows, o, 120, 16, 8, 10, &gn.size);
            }
            break;
        }
        Item &main = gn.items[0];
        main.line = st.line;
        if (st.kind == SState::Normal && st.descs.isEmpty()) {
            main.labelFrom = st.labelFrom;
            main.labelTo = st.labelTo;
        }
        main.lines = st.lines;
        for (int l : styles.linesOf.value(st.id))
            if (!main.lines.contains(l)) main.lines << l;
        const Css css = styles.styleFor(st.id);
        if (css.any())
            for (Item &it : gn.items)
                if (it.key == key || isLinear(it.e.type) || it.e.type == Type::Text) applyCss(it, css, it.key == key);
        g.add(gn);
        if (st.kind == SState::Normal) ++shown;
    }
    QHash<QString, int> seenPairs;
    for (const STrans &t : std::as_const(trans)) {
        const SState &a = states[t.from], &b = states[t.to];
        const QString pair = a.id + QLatin1Char('>') + b.id;
        const int k = seenPairs.value(pair, 0);
        seenPairs.insert(pair, k + 1);
        GEdge ge;
        ge.item = arrow(QStringLiteral("e:%1#%2").arg(pair).arg(k), QStringLiteral("n:") + a.id, QStringLiteral("n:") + b.id, t.label);
        ge.item.line = t.line;
        ge.item.labelFrom = t.labelFrom;
        ge.item.labelTo = t.labelTo;
        ge.item.lines = {t.line};
        ge.layFrom = a.composite ? QStringLiteral("#cl:") + pathOf(t.from) : QStringLiteral("n:") + a.id;
        ge.layTo = b.composite ? QStringLiteral("#cl:") + pathOf(t.to) : QStringLiteral("n:") + b.id;
        g.edges << ge;
    }
    const Placed placed = emitGraph(g, r, o);

    // Notes beside their states, joined with a dotted line
    QList<QRectF> taken;
    for (const QRectF &b : placed.boxes) taken << b;
    for (int k = 0; k < notes.size(); ++k) {
        const SNote &nt = notes[k];
        const QString stateKey = QStringLiteral("n:") + states[nt.state].id;
        if (!placed.boxes.contains(stateKey)) continue;
        const QRectF anchor = placed.boxes.value(stateKey);
        const QString text = wrapText(nt.text, kSmall, o, 220);
        const QSizeF size = fitLabel(text, o, kSmall, QSizeF(120, 50), 240);
        const QRectF at = besideFree(anchor, size, nt.right, taken);
        taken << at;
        const QString key = QStringLiteral("note:%1").arg(k);
        Item sticky = box(Type::Sticky, key, at, text, kSmall);
        sticky.e.fill = QColor("#FDE68A");
        sticky.e.fillKind = Fill::Solid;
        sticky.line = nt.line;
        sticky.labelFrom = nt.textFrom;
        sticky.labelTo = nt.textTo;
        sticky.lines = nt.lines;
        r.items << sticky;
        Item join = arrow(key + QStringLiteral("/line"), key, stateKey, QString(), false);
        join.e.dash = Dash::Dotted;
        const bool rightOf = at.center().x() >= anchor.center().x();
        join.fromAt = QPointF(rightOf ? 0 : 1, 0.5);
        join.toAt = QPointF(rightOf ? 1 : 0, 0.5);
        const int ni = g.nodeAt.value(stateKey, -1);
        if (ni >= 0) join.toAt = snapSide(g.nodes[ni].items[0], join.toAt, g.nodes[ni].snap);
        join.lines = nt.lines;
        r.items << join;
    }
    titleFromSource(s, r, o, Words(), -1);
    uniqueKeys(r.items);
    QStringList parts;
    if (shown) parts << counted(shown, tr("%1 state"), tr("%1 states"));
    if (!trans.isEmpty()) parts << counted(int(trans.size()), tr("%1 transition"), tr("%1 transitions"));
    if (!notes.isEmpty()) parts << counted(int(notes.size()), tr("%1 note"), tr("%1 notes"));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateState()
{
    return QStringLiteral(
        "stateDiagram-v2\n"
        "    %% Zirah Screenshot, from key press to picture\n"
        "    state picked <<choice>>\n"
        "    [*] --> Idle\n"
        "    Idle --> Choosing : Print Screen\n"
        "    Choosing --> Idle : Esc\n"
        "    Choosing --> picked : area chosen\n"
        "    picked --> Editing : edit first\n"
        "    picked --> Saved : quick save\n"
        "    state Editing {\n"
        "        [*] --> Drawing\n"
        "        Drawing --> Cropping : C\n"
        "        Cropping --> Drawing : Enter\n"
        "    }\n"
        "    Editing --> Saved : Ctrl+S\n"
        "    Editing --> Whiteboard : Send to Whiteboard\n"
        "    Saved --> [*]\n"
        "    Whiteboard --> [*]\n"
        "    note right of Saved : Kept in Pictures/Screenshots\n");
}

// ---- block diagrams ---------------------------------------------------------------------------

namespace
{
struct BNode {
    enum Kind { Leaf, Space, BlockArrow, Group } kind = Leaf;
    QString id, label;
    bool hasLabel = false;
    Shape shape = Shape::Rect;
    int span = 1;
    int line = -1, labelFrom = -1, labelTo = -1;
    QList<int> lines;
    QString arrowDir;           // right left up down x y
    int parent = -1;
    int columns = -1;           // groups: -1 = all in one row
    QList<int> children;
    // grid, worked out when measured
    QList<QPoint> cells;        // per child: column, row
    qreal colW = 0;
    QList<qreal> rowH;
    QSizeF natural;
    qreal titleH = 0;
};

struct BEdge {
    QString from, to;
    Link link;
    int line = -1, labelFrom = -1, labelTo = -1;
};

int readSpan(const QString &t, int &p, bool *bad)
{
    // :N after a block
    if (p + 1 < t.size() && t[p] == QLatin1Char(':') && t[p + 1].isDigit()) {
        int e = p + 1;
        while (e < t.size() && t[e].isDigit()) ++e;
        bool ok = false;
        const int v = t.mid(p + 1, std::min(e - p - 1, 6)).toInt(&ok);
        p = e;
        return ok ? std::clamp(v, 1, 64) : 1;
    }
    if (p < t.size() && t[p] == QLatin1Char(':') && !(p + 2 < t.size() && t.mid(p, 3) == QLatin1String(":::"))) {
        *bad = true;
        return 1;
    }
    return 1;
}

QList<QPointF> arrowPoints(const QString &dir)
{
    // Wide shafts, so the words fit inside
    if (dir == QLatin1String("left")) return {{0.98, 0.25}, {0.38, 0.25}, {0.38, 0.04}, {0.02, 0.5}, {0.38, 0.96}, {0.38, 0.75}, {0.98, 0.75}};
    if (dir == QLatin1String("up")) return {{0.22, 0.98}, {0.22, 0.38}, {0.04, 0.38}, {0.5, 0.02}, {0.96, 0.38}, {0.78, 0.38}, {0.78, 0.98}};
    if (dir == QLatin1String("down")) return {{0.22, 0.02}, {0.22, 0.62}, {0.04, 0.62}, {0.5, 0.98}, {0.96, 0.62}, {0.78, 0.62}, {0.78, 0.02}};
    if (dir == QLatin1String("x"))
        return {{0.02, 0.5}, {0.24, 0.04}, {0.24, 0.25}, {0.76, 0.25}, {0.76, 0.04}, {0.98, 0.5}, {0.76, 0.96}, {0.76, 0.75}, {0.24, 0.75}, {0.24, 0.96}};
    if (dir == QLatin1String("y"))
        return {{0.5, 0.02}, {0.96, 0.24}, {0.78, 0.24}, {0.78, 0.76}, {0.96, 0.76}, {0.5, 0.98}, {0.04, 0.76}, {0.22, 0.76}, {0.22, 0.24}, {0.04, 0.24}};
    return {{0.02, 0.25}, {0.62, 0.25}, {0.62, 0.04}, {0.98, 0.5}, {0.62, 0.96}, {0.62, 0.75}, {0.02, 0.75}};
}
}

Result readBlock(const Source &s, const Options &o)
{
    Result r;
    QList<BNode> nodes;
    QHash<QString, int> byId;
    QList<BEdge> edges;
    Styles styles;
    BNode root;
    root.kind = BNode::Group;
    nodes << root;
    QList<int> open = {0};
    bool capped = false;
    int anon = 0;
    int overDepth = 0;

    auto add = [&](BNode b) -> int {
        if (nodes.size() >= kMaxNodes) {
            capped = true;
            return -1;
        }
        b.parent = open.last();
        const int i = int(nodes.size());
        nodes << b;
        nodes[b.parent].children << i;
        if (!b.id.isEmpty()) byId.insert(b.id, i);
        return i;
    };

    for (int li = s.header + 1; li < s.count() && li >= 1; ++li) {
        if (r.diagnostics.size() > 400) break;
        if (skipAccessibility(s, li)) continue;
        const QList<Stmt> sts = splitLine(s.code[li], li + 1, false);
        if (sts.isEmpty()) continue;
        const Stmt &st = sts.first();
        const QString &t = st.t;
        const int n = int(t.size());
        const QString w = leadingWord(t);
        if (w == QLatin1String("columns")) {
            const QString v = t.mid(w.size()).trimmed();
            if (v == QLatin1String("auto")) {
                nodes[open.last()].columns = -1;
                continue;
            }
            bool ok = false;
            const int c = v.left(6).toInt(&ok);
            if (!ok || c < 1) {
                r.diagnostics << problem(st.line, st.col + int(w.size()), n - int(w.size()), tr("columns needs a number, like: columns 3"));
                continue;
            }
            nodes[open.last()].columns = std::min(c, 64);
            continue;
        }
        if (w == QLatin1String("end") && n == 3) {
            if (overDepth > 0) {
                --overDepth;
                continue;
            }
            if (open.size() <= 1) {
                r.diagnostics << problem(st.line, st.col, 3, tr("There’s no block to end here. Remove this end, or start one with: block:name"));
                continue;
            }
            nodes[open.last()].lines << st.line;
            open.removeLast();
            continue;
        }
        if (w == QLatin1String("click") || w == QLatin1String("href")) {
            r.diagnostics << skipped(st.line, st.col, n, linksSkipped());
            continue;
        }
        if (styles.read(st, r.diagnostics)) continue;
        if (w == QLatin1String("block") && (n == 5 || t[5] == QLatin1Char(':') || t[5].isSpace())) {
            if (open.size() > kMaxDepth) {
                if (overDepth++ == 0)
                    r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: blocks more than %1 deep are drawn inside the %1th.").arg(kMaxDepth));
                continue;
            }
            BNode b;
            b.kind = BNode::Group;
            b.line = st.line;
            b.lines << st.line;
            int p = 5;
            if (p < n && t[p] == QLatin1Char(':')) {
                ++p;
                NodeRef ref;
                if (readNodeRef(t, p, ref, false)) {
                    b.id = ref.id;
                    if (ref.hasShape && !ref.label.isEmpty()) {
                        b.label = ref.label;
                        b.hasLabel = true;
                        b.labelFrom = st.col + ref.labelFrom;
                        b.labelTo = st.col + ref.labelTo;
                    }
                    if (!ref.cls.isEmpty()) styles.addClass(ref.id, ref.cls);
                    p = ref.end;
                } else if (!ref.error.isEmpty()) {
                    r.diagnostics << problem(st.line, st.col + ref.errorAt, ref.errorLen, ref.error);
                    continue;
                }
                bool bad = false;
                b.span = readSpan(t, p, &bad);
                if (bad) {
                    r.diagnostics << problem(st.line, st.col + p, n - p, tr("A block’s width is a number after a colon, like: block:base:3"));
                    continue;
                }
            }
            if (b.id.isEmpty()) b.id = QStringLiteral("block%1").arg(++anon);
            if (byId.contains(b.id)) b.id += QStringLiteral("~%1").arg(nodes.size());
            const int i = add(b);
            if (i < 0) continue;
            open << i;
            if (skipSpaces(t, p) < n) r.diagnostics << skipped(st.line, st.col + p, n - p, tr("Skipped: put a block’s contents on the lines after it."));
            continue;
        }
        // Blocks, spaces, block arrows and links: a b:2 space c<["words"]>(right) a --> b
        int p = 0;
        QString prev;
        Link pending;
        bool havePending = false;
        while (p < n) {
            p = skipSpaces(t, p);
            if (p >= n) break;
            if (startsWithWord(t.mid(p), QStringLiteral("space"))) {
                int q = p + 5;
                bool bad = false;
                BNode sp;
                sp.kind = BNode::Space;
                sp.span = readSpan(t, q, &bad);
                if (bad || havePending) {
                    r.diagnostics << problem(st.line, st.col + p, q - p + 1, havePending ? tr("An arrow can’t point at a space. Point it at a block, like: a --> b")
                                                                                        : tr("A space’s width is a number after a colon, like: space:2"));
                    break;
                }
                add(sp);
                p = q;
                prev.clear();
                continue;
            }
            const int e = idEnd(t, p);
            if (e == p) {
                r.diagnostics << problem(st.line, st.col + p, n - p, tr("Mermaid doesn’t know what this means. Blocks start with a name, like: a[\"Build\"]"));
                break;
            }
            QString id = t.mid(p, e - p);
            if (t.mid(e, 2) == QLatin1String("<[")) {
                // A block arrow: id<["words"]>(right)
                int a = skipSpaces(t, e + 2), close = -1;
                int from = a;
                if (a < n && t[a] == QLatin1Char('"')) {
                    const int q = int(t.indexOf(QLatin1Char('"'), a + 1));
                    if (q > 0) from = q + 1;
                }
                close = int(t.indexOf(QLatin1String("]>"), from));
                if (close < 0) {
                    r.diagnostics << problem(st.line, st.col + e, n - e, tr("A block arrow’s words end with ]> and a direction, like: next<[\"then\"]>(right)"));
                    break;
                }
                int b = close;
                while (b > a && t[b - 1].isSpace()) --b;
                int q = close + 2;
                QString dir;
                if (q < n && t[q] == QLatin1Char('(')) {
                    const int c2 = int(t.indexOf(QLatin1Char(')'), q));
                    if (c2 > q) {
                        dir = t.mid(q + 1, c2 - q - 1).trimmed().toLower();
                        q = c2 + 1;
                    }
                }
                static const QStringList dirs = {"right", "left", "up", "down", "x", "y"};
                if (!dirs.contains(dir)) {
                    r.diagnostics << problem(st.line, st.col + close + 2, std::max(1, q - close - 2),
                                             tr("A block arrow points right, left, up, down, x or y, like: next<[\"then\"]>(right)"));
                    break;
                }
                BNode ba;
                ba.kind = BNode::BlockArrow;
                ba.id = byId.contains(id) ? id + QStringLiteral("~%1").arg(nodes.size()) : id;
                ba.label = cleanLabel(t.mid(a, b - a));
                ba.hasLabel = true;
                ba.arrowDir = dir;
                ba.line = st.line;
                ba.labelFrom = st.col + a;
                ba.labelTo = st.col + b;
                ba.lines << st.line;
                bool bad = false;
                ba.span = readSpan(t, q, &bad);
                add(ba);
                p = q;
                prev.clear();
                continue;
            }
            NodeRef ref;
            if (!readNodeRef(t, p, ref, false)) {
                if (!ref.error.isEmpty()) r.diagnostics << problem(st.line, st.col + ref.errorAt, ref.errorLen, ref.error);
                break;
            }
            int q = ref.end;
            bool bad = false;
            const int span = readSpan(t, q, &bad);
            if (bad) {
                r.diagnostics << problem(st.line, st.col + q, n - q, tr("A block’s width is a number after a colon, like: a:2"));
                break;
            }
            if (!ref.cls.isEmpty()) styles.addClass(ref.id, ref.cls);
            if (!ref.warning.isEmpty()) r.diagnostics << skipped(st.line, st.col + ref.start, ref.end - ref.start, ref.warning);
            int i = byId.value(id, -1);
            if (i < 0 || nodes[i].kind == BNode::Group) {
                BNode b;
                b.id = i < 0 ? id : id + QStringLiteral("~%1").arg(nodes.size());
                b.line = st.line;
                i = add(b);
                if (i >= 0 && b.id != id) byId.insert(id, i);
            }
            if (i >= 0) {
                BNode &b = nodes[i];
                if (ref.hasShape) {
                    b.shape = ref.shape;
                    b.label = ref.label;
                    b.hasLabel = true;
                    b.line = st.line;
                    b.labelFrom = ref.labelFrom < 0 ? -1 : st.col + ref.labelFrom;
                    b.labelTo = ref.labelTo < 0 ? -1 : st.col + ref.labelTo;
                }
                if (span > 1) b.span = span;
                if (b.lines.isEmpty() || b.lines.last() != st.line) b.lines << st.line;
                id = b.id;
            }
            if (havePending && !prev.isEmpty() && i >= 0) {
                if (edges.size() < kMaxEdges) {
                    BEdge be;
                    be.from = prev;
                    be.to = id;
                    be.link = pending;
                    be.line = st.line;
                    be.labelFrom = pending.labelFrom < 0 ? -1 : st.col + pending.labelFrom;
                    be.labelTo = pending.labelTo < 0 ? -1 : st.col + pending.labelTo;
                    edges << be;
                } else {
                    capped = true;
                }
            }
            havePending = false;
            prev = i >= 0 ? id : QString();
            p = skipSpaces(t, q);
            if (p >= n) break;
            const Link k = readLink(t, p);
            if (!k.error.isEmpty()) {
                r.diagnostics << problem(st.line, st.col + k.errorAt, k.errorLen, k.error);
                break;
            }
            if (k.found) {
                p = skipSpaces(t, k.end);
                if (p >= n) {
                    r.diagnostics << problem(st.line, st.col + std::max(0, k.end - 1), 1, tr("The arrow has nothing after it. Add a block, like: a --> b"));
                    break;
                }
                pending = k;
                havePending = true;
            }
        }
    }
    for (int k = 1; k < open.size(); ++k) r.diagnostics << problem(nodes[open[k]].line, 0, 0, tr("This block never ends. Add a line with end after its contents."));
    if (capped) r.diagnostics << skipped(s.header + 1, 0, 0, tr("Only the first %1 blocks and %2 arrows are drawn.").arg(kMaxNodes).arg(kMaxEdges));
    if (!r.ok()) return r;

    // ---- the grid: measured from the inside out, then placed from the outside in ----
    const qreal gap = 22, pad = 14;
    std::function<QSizeF(int, int)> measure = [&](int i, int depth) -> QSizeF {
        BNode &b = nodes[i];
        switch (b.kind) {
        case BNode::Space: b.natural = QSizeF(0, 0); return b.natural;
        case BNode::BlockArrow: {
            const QSizeF t = textSize(b.label.isEmpty() ? QStringLiteral(" ") : b.label, kSmall, o);
            const bool vertical = b.arrowDir == QLatin1String("up") || b.arrowDir == QLatin1String("down") || b.arrowDir == QLatin1String("y");
            b.natural = vertical ? QSizeF(std::max<qreal>(70, (t.width() + 12) / 0.56), std::max<qreal>(84, t.height() * 2.6))
                                 : QSizeF(std::max<qreal>(100, (t.width() + 16) / 0.56), std::max<qreal>(60, (t.height() + 6) / 0.5));
            return b.natural;
        }
        case BNode::Leaf:
            b.natural = shapeSize(b.shape, b.hasLabel ? b.label : b.id, o);
            if (b.shape == Shape::Rect || b.shape == Shape::Round) b.natural = b.natural.expandedTo(QSizeF(100, 52));
            return b.natural;
        case BNode::Group: break;
        }
        QList<int> kids = b.children;
        int total = 0;
        for (int c : kids) total += nodes[c].span;
        const int cols = b.columns > 0 ? b.columns : std::max(1, std::min(total, 64));
        b.cells.clear();
        int col = 0, row = 0;
        for (int c : kids) {
            int span = std::min(nodes[c].span, cols);
            nodes[c].span = span;
            if (col + span > cols) {
                col = 0;
                ++row;
            }
            b.cells << QPoint(col, row);
            col += span;
            if (col >= cols) {
                col = 0;
                ++row;
            }
        }
        const int rows = b.cells.isEmpty() ? 0 : b.cells.last().y() + 1 + (col == 0 && !kids.isEmpty() ? -1 : 0) + (col == 0 ? 0 : 0);
        int rowCount = 0;
        for (const QPoint &c : std::as_const(b.cells)) rowCount = std::max(rowCount, c.y() + 1);
        Q_UNUSED(rows);
        b.colW = 0;
        b.rowH = QList<qreal>(rowCount, 0);
        for (int k = 0; k < kids.size(); ++k) {
            const QSizeF ns = depth < kMaxDepth + 2 ? measure(kids[k], depth + 1) : QSizeF(100, 52);
            const int span = nodes[kids[k]].span;
            b.colW = std::max(b.colW, (ns.width() - (span - 1) * gap) / span);
            b.rowH[b.cells[k].y()] = std::max(b.rowH[b.cells[k].y()], ns.height());
        }
        for (qreal &h : b.rowH)
            if (h <= 0) h = 52;
        if (b.colW <= 0) b.colW = 100;
        b.titleH = b.hasLabel ? textSize(b.label, kLabel, o).height() + 8 : 0;
        qreal h = 0;
        for (int k = 0; k < b.rowH.size(); ++k) h += b.rowH[k] + (k ? gap : 0);
        qreal w = cols * b.colW + (cols - 1) * gap;
        if (kids.isEmpty()) {
            w = 100;
            h = 40;
        }
        const qreal edge = i == 0 ? 0 : pad;
        b.natural = QSizeF(w + 2 * edge, h + 2 * edge + b.titleH);
        if (b.hasLabel) b.natural.setWidth(std::max(b.natural.width(), textSize(b.label, kLabel, o).width() + 2 * pad));
        return b.natural;
    };
    measure(0, 0);

    QList<Item> groupsOut, leavesOut;
    QHash<QString, QRectF> boxes;
    QHash<QString, const Item *> shapes;
    QList<QRectF> obstacles;
    std::function<void(int, QRectF, int)> place = [&](int i, QRectF cell, int depth) {
        BNode &b = nodes[i];
        const QString key = QStringLiteral("n:") + b.id;
        if (b.kind == BNode::Space) return;
        if (b.kind == BNode::Leaf || b.kind == BNode::BlockArrow) {
            QRectF at = cell;
            const bool keepSize = b.kind == BNode::BlockArrow || b.shape == Shape::Circle || b.shape == Shape::DoubleCircle || b.shape == Shape::Diamond
                                  || b.shape == Shape::SmallCircle || b.shape == Shape::FramedCircle || b.shape == Shape::Choice;
            if (keepSize) at = QRectF(cell.center() - QPointF(b.natural.width() / 2, b.natural.height() / 2), b.natural);
            QList<Item> items;
            if (b.kind == BNode::BlockArrow) {
                Item it = box(Type::Polygon, key, QRectF(QPointF(0, 0), at.size()), b.label, kSmall);
                it.e.points = arrowPoints(b.arrowDir);
                items << it;
            } else {
                items = shapeItems(b.shape, key, at.size(), b.hasLabel ? b.label : b.id);
            }
            for (Item &it : items) translateItem(it, at.topLeft());
            Item &main = items[0];
            main.line = b.line;
            main.labelFrom = b.labelFrom;
            main.labelTo = b.labelTo;
            main.lines = b.lines;
            for (int l : styles.linesOf.value(b.id))
                if (!main.lines.contains(l)) main.lines << l;
            const Css css = styles.styleFor(b.id);
            if (css.any())
                for (Item &it : items)
                    if (it.key == key || it.e.fillKind != Fill::Solid) applyCss(it, css, it.key == key);
            boxes.insert(key, main.e.box);
            obstacles << main.e.box;
            leavesOut << items;
            return;
        }
        // A group: its frame (not the whole diagram's), then its cells
        if (i != 0) {
            Item frame = box(Type::Rect, key, cell);
            frame.e.round = true;
            frame.e.width = 1.5;
            frame.line = b.line;
            frame.lines = b.lines;
            for (int l : styles.linesOf.value(b.id))
                if (!frame.lines.contains(l)) frame.lines << l;
            const Css css = styles.styleFor(b.id);
            if (css.any()) applyCss(frame, css);
            groupsOut << frame;
            boxes.insert(key, cell);
            if (b.hasLabel) {
                Item t = words(key + QStringLiteral("/title"), cell.topLeft() + QPointF(pad, pad - 4), b.label, o, kLabel);
                t.line = b.line;
                t.labelFrom = b.labelFrom;
                t.labelTo = b.labelTo;
                t.groupKey = key;
                groupsOut.last().groupKey = key;
                groupsOut << t;
            }
        }
        const qreal edge = i == 0 ? 0 : pad;
        const QRectF inner = cell.adjusted(edge, edge + b.titleH, -edge, -edge);
        int cols = 1;
        for (int k = 0; k < b.children.size(); ++k) cols = std::max(cols, b.cells[k].x() + nodes[b.children[k]].span);
        if (b.columns > 0) cols = b.columns;
        const qreal colW = std::max(b.colW, (inner.width() - (cols - 1) * gap) / cols);
        QList<qreal> rowTop;
        qreal y = inner.top();
        for (qreal h : std::as_const(b.rowH)) {
            rowTop << y;
            y += h + gap;
        }
        for (int k = 0; k < b.children.size() && k < b.cells.size(); ++k) {
            const QPoint c = b.cells[k];
            const int span = nodes[b.children[k]].span;
            if (c.y() >= rowTop.size()) continue;
            const QRectF at(inner.left() + c.x() * (colW + gap), rowTop[c.y()], span * colW + (span - 1) * gap, b.rowH[c.y()]);
            if (depth < kMaxDepth + 2) place(b.children[k], at, depth + 1);
        }
    };
    place(0, QRectF(QPointF(0, 0), nodes[0].natural), 0);
    r.items << groupsOut << leavesOut;
    for (const Item &it : std::as_const(r.items)) shapes.insert(it.key, &it);

    QHash<QString, int> seenPairs;
    QList<Item> arrowsOut;
    for (const BEdge &be : std::as_const(edges)) {
        const QString fk = QStringLiteral("n:") + be.from, tk = QStringLiteral("n:") + be.to;
        if (!boxes.contains(fk) || !boxes.contains(tk)) continue;
        const QString pair = be.from + QLatin1Char('>') + be.to;
        const int k = seenPairs.value(pair, 0);
        seenPairs.insert(pair, k + 1);
        Item it = linkItem(QStringLiteral("e:%1#%2").arg(pair).arg(k), fk, tk, be.link);
        it.line = be.line;
        it.labelFrom = be.labelFrom;
        it.labelTo = be.labelTo;
        it.lines = {be.line};
        if (be.link.kind == Link::Invisible) continue;
        if (fk == tk) {
            it.fromAt = QPointF(1, 0.5);
            it.toAt = QPointF(0.5, 0);
            it.e.bend = 38;
        } else {
            const Item *sa = shapes.value(fk), *sb = shapes.value(tk);
            chooseSides(boxes.value(fk), sa, true, boxes.value(tk), sb, true, Layout::Direction::TB, obstacles, true, &it.fromAt, &it.toAt);
        }
        arrowsOut << it;
    }
    finishArrows(arrowsOut, boxes, shapes, o);
    const int arrows = int(arrowsOut.size());
    r.items << arrowsOut;
    titleFromSource(s, r, o, Words(), -1);
    uniqueKeys(r.items);
    int blocks = 0;
    for (const BNode &b : std::as_const(nodes)) blocks += b.kind == BNode::Leaf || b.kind == BNode::BlockArrow ? 1 : 0;
    QStringList parts;
    if (blocks) parts << counted(blocks, tr("%1 block"), tr("%1 blocks"));
    if (arrows) parts << counted(arrows, tr("%1 arrow"), tr("%1 arrows"));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateBlock()
{
    return QStringLiteral(
        "block-beta\n"
        "    %% What a Zirah desktop is made of\n"
        "    columns 3\n"
        "    screenshot[\"Screenshot\"] whiteboard[\"Whiteboard\"] files[\"Files\"]\n"
        "    space qt<[\"Qt 6.8\"]>(down) space\n"
        "    block:desktop:3\n"
        "        shell[\"Zirah shell\"] wayfire[\"Wayfire\"] pipewire[\"PipeWire\"]\n"
        "    end\n"
        "    block:guard:3\n"
        "        columns 2\n"
        "        firewall[\"nftables firewall\"] usbguard[\"USBGuard\"]\n"
        "    end\n"
        "    block:base:3\n"
        "        kernel[(\"Debian kernel\")]\n"
        "    end\n"
        "    screenshot --> whiteboard\n"
        "    classDef core fill:#BFDBFE\n"
        "    class shell,wayfire,pipewire core\n"
        "    style firewall fill:#FECACA\n");
}

// ---- architecture diagrams ------------------------------------------------------------------------

namespace
{
struct AThing {
    QString id, title, icon;
    bool group = false, junction = false;
    QString parentId;
    int parent = -1;
    int line = -1, titleFrom = -1, titleTo = -1;
    QList<int> lines;
    QSizeF size;
};

struct AEdge {
    QString a, b;
    QChar sa, sb;
    bool headA = false, headB = false, groupA = false, groupB = false;
    int line = -1;
    QString label;
    int labelFrom = -1, labelTo = -1;
};

QPointF sideAt(QChar s)
{
    switch (s.toUpper().toLatin1()) {
    case 'L': return {0, 0.5};
    case 'R': return {1, 0.5};
    case 'T': return {0.5, 0};
    default: return {0.5, 1};
    }
}

QPoint sideDir(QChar s)
{
    switch (s.toUpper().toLatin1()) {
    case 'L': return {-1, 0};
    case 'R': return {1, 0};
    case 'T': return {0, -1};
    default: return {0, 1};
    }
}

QString symbolForIcon(const QString &iconIn)
{
    const QString icon = iconIn.trimmed().toLower();
    if (icon == QLatin1String("cloud") || icon == QLatin1String("internet")) return QStringLiteral("cloud");
    if (icon == QLatin1String("database") || icon == QLatin1String("disk") || icon == QLatin1String("db")) return QStringLiteral("database");
    if (icon == QLatin1String("server")) return QStringLiteral("server");
    static const QStringList known = {"laptop", "desktop", "router", "phone", "document"};
    if (known.contains(icon)) return icon;
    if (icon.contains(QLatin1String("database")) || icon.contains(QLatin1String("sql")) || icon.contains(QLatin1String("storage")) || icon.contains(QLatin1String("disk")))
        return QStringLiteral("database");
    if (icon.contains(QLatin1String("cloud")) || icon.contains(QLatin1String("internet")) || icon.contains(QLatin1String("globe"))) return QStringLiteral("cloud");
    return QStringLiteral("server");
}
}

Result readArchitecture(const Source &s, const Options &o)
{
    Result r;
    QList<AThing> things;
    QHash<QString, int> byId;
    QList<AEdge> edges;
    Words title;
    int titleLine = -1;
    bool capped = false;

    for (int li = s.header + 1; li < s.count() && li >= 1; ++li) {
        if (r.diagnostics.size() > 400) break;
        if (skipAccessibility(s, li)) continue;
        const QList<Stmt> sts = splitLine(s.code[li], li + 1, false);
        if (sts.isEmpty()) continue;
        const Stmt &st = sts.first();
        const QString &t = st.t;
        const int n = int(t.size());
        const QString w = leadingWord(t);
        if (w == QLatin1String("title")) {
            title = restAfter(st, 5);
            titleLine = st.line;
            continue;
        }
        if (w == QLatin1String("group") || w == QLatin1String("service") || w == QLatin1String("junction")) {
            AThing a;
            a.group = w == QLatin1String("group");
            a.junction = w == QLatin1String("junction");
            a.line = st.line;
            a.lines << st.line;
            int p = skipSpaces(t, int(w.size()));
            const int e = idEnd(t, p);
            if (e == p) {
                r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p),
                                         a.junction ? tr("A junction needs a name, like: junction middle")
                                                    : tr("%1 needs a name, like: %1 db(database)[Database]").arg(w));
                continue;
            }
            a.id = t.mid(p, e - p);
            p = e;
            if (!a.junction && p < n && t[p] == QLatin1Char('(')) {
                const int c = int(t.indexOf(QLatin1Char(')'), p));
                if (c < 0) {
                    r.diagnostics << problem(st.line, st.col + p, n - p, tr("The icon starts with ( but never ends. Add ) after it, like: %1 db(database)[Database]").arg(w));
                    continue;
                }
                a.icon = t.mid(p + 1, c - p - 1).trimmed();
                p = c + 1;
            }
            if (!a.junction && p < n && t[p] == QLatin1Char('[')) {
                const int c = int(t.indexOf(QLatin1Char(']'), p));
                if (c < 0) {
                    r.diagnostics << problem(st.line, st.col + p, n - p, tr("The title starts with [ but never ends. Add ] after it, like: %1 db(database)[Database]").arg(w));
                    continue;
                }
                int x = skipSpaces(t, p + 1), y = c;
                while (y > x && t[y - 1].isSpace()) --y;
                a.title = cleanLabel(t.mid(x, y - x));
                a.titleFrom = st.col + x;
                a.titleTo = st.col + y;
                p = c + 1;
            }
            p = skipSpaces(t, p);
            if (startsWithWord(t.mid(p), QStringLiteral("in"))) {
                const int q = skipSpaces(t, p + 2);
                const int qe = idEnd(t, q);
                if (qe == q) {
                    r.diagnostics << problem(st.line, st.col + p, n - p, tr("Say which group it’s in, like: %1 db(database)[Database] in api").arg(w));
                    continue;
                }
                a.parentId = t.mid(q, qe - q);
                p = skipSpaces(t, qe);
            }
            if (p < n) r.diagnostics << skipped(st.line, st.col + p, n - p, tr("Skipped: Whiteboard doesn’t know “%1” here.").arg(t.mid(p)));
            if (byId.contains(a.id)) {
                r.diagnostics << problem(st.line, st.col + skipSpaces(t, int(w.size())), int(a.id.size()), tr("“%1” is already used. Give each one its own name.").arg(a.id));
                continue;
            }
            if (things.size() >= kMaxNodes) {
                capped = true;
                continue;
            }
            byId.insert(a.id, int(things.size()));
            things << a;
            continue;
        }
        if (w == QLatin1String("click") || w == QLatin1String("href")) {
            r.diagnostics << skipped(st.line, st.col, n, linksSkipped());
            continue;
        }
        // An edge: a:R --> L:b, a{group}:B -- T:b
        AEdge ed;
        ed.line = st.line;
        int p = 0;
        const int e1 = idEnd(t, p);
        if (e1 == 0) {
            r.diagnostics << problem(st.line, st.col, n, tr("Mermaid doesn’t know what this means. Write a service, a group, or an edge like: db:R --> L:api"));
            continue;
        }
        ed.a = t.left(e1);
        p = e1;
        if (t.mid(p, 7) == QLatin1String("{group}")) {
            ed.groupA = true;
            p += 7;
        }
        const QString sides = QStringLiteral("LRTBlrtb");
        auto sideError = [&](int at) {
            r.diagnostics << problem(st.line, st.col + at, std::max(1, std::min(3, n - at)),
                                     tr("Each end of an edge says which side it joins: L, R, T or B, like: db:R --> L:api"));
        };
        if (!(p + 1 < n && t[p] == QLatin1Char(':') && sides.contains(t[p + 1]))) {
            sideError(p);
            continue;
        }
        ed.sa = t[p + 1];
        p = skipSpaces(t, p + 2);
        // the line: <-- --> <--> -- (maybe with -[words]-)
        if (p < n && t[p] == QLatin1Char('<')) {
            ed.headA = true;
            ++p;
        }
        if (!(p < n && t[p] == QLatin1Char('-'))) {
            r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("Join the two ends with --, -->, <-- or <-->, like: db:R --> L:api"));
            continue;
        }
        ++p;
        if (p < n && t[p] == QLatin1Char('[')) {
            const int c = int(t.indexOf(QLatin1Char(']'), p));
            if (c < 0) {
                r.diagnostics << problem(st.line, st.col + p, n - p, tr("The edge’s words start with [ but never end, like: db:R -[reads]- L:api"));
                continue;
            }
            ed.label = cleanLabel(t.mid(p + 1, c - p - 1));
            ed.labelFrom = st.col + p + 1;
            ed.labelTo = st.col + c;
            p = c + 1;
        }
        if (!(p < n && t[p] == QLatin1Char('-'))) {
            r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("Join the two ends with --, -->, <-- or <-->, like: db:R --> L:api"));
            continue;
        }
        while (p < n && t[p] == QLatin1Char('-')) ++p;
        if (p < n && t[p] == QLatin1Char('>')) {
            ed.headB = true;
            ++p;
        }
        p = skipSpaces(t, p);
        if (!(p + 1 < n && sides.contains(t[p]) && t[p + 1] == QLatin1Char(':'))) {
            if (p >= n) r.diagnostics << problem(st.line, st.col + std::max(0, p - 1), 1, tr("The edge has nothing after it. Add a side and a service, like: db:R --> L:api"));
            else sideError(p);
            continue;
        }
        ed.sb = t[p];
        p += 2;
        const int e2 = idEnd(t, p);
        if (e2 == p) {
            r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("The edge has nothing after it. Add a service, like: db:R --> L:api"));
            continue;
        }
        ed.b = t.mid(p, e2 - p);
        p = e2;
        if (t.mid(p, 7) == QLatin1String("{group}")) {
            ed.groupB = true;
            p += 7;
        }
        if (skipSpaces(t, p) < n) r.diagnostics << skipped(st.line, st.col + p, n - p, tr("Skipped: Whiteboard doesn’t know “%1” here.").arg(t.mid(p).trimmed()));
        if (edges.size() >= kMaxEdges) {
            capped = true;
            continue;
        }
        edges << ed;
    }
    if (capped) r.diagnostics << skipped(s.header + 1, 0, 0, tr("Only the first %1 services and %2 edges are drawn.").arg(kMaxNodes).arg(kMaxEdges));
    if (!r.ok()) return r;

    // Groups hold things (never themselves, even through others)
    for (AThing &a : things) {
        if (a.parentId.isEmpty()) continue;
        const int p = byId.value(a.parentId, -1);
        if (p < 0 || !things[p].group) {
            r.diagnostics << skipped(a.line, 0, 0, tr("Skipped: there’s no group called “%1”, so “%2” is drawn outside any group.").arg(a.parentId, a.id));
            continue;
        }
        a.parent = p;
    }
    for (int i = 0; i < things.size(); ++i) {
        int c = things[i].parent, guard = 0;
        while (c >= 0 && guard++ <= kMaxDepth) {
            if (c == i) break;
            c = things[c].parent;
        }
        if (c == i) {
            r.diagnostics << skipped(things[i].line, 0, 0, tr("Skipped: “%1” can’t be inside itself; it’s drawn outside any group.").arg(things[i].id));
            things[i].parent = -1;
        } else if (guard > kMaxDepth) {
            r.diagnostics << skipped(things[i].line, 0, 0, tr("Skipped: groups more than %1 deep; “%2” is drawn outside them.").arg(kMaxDepth).arg(things[i].id));
            things[i].parent = -1;
        }
    }
    QList<AEdge> good;
    for (const AEdge &ed : std::as_const(edges)) {
        const bool okA = byId.contains(ed.a) && !things[byId.value(ed.a)].group, okB = byId.contains(ed.b) && !things[byId.value(ed.b)].group;
        if (!okA || !okB) {
            r.diagnostics << skipped(ed.line, 0, 0, tr("Skipped: there’s no service or junction called “%1”.").arg(!okA ? ed.a : ed.b));
            continue;
        }
        good << ed;
    }
    edges = good;

    // Sizes: a service is its icon with its title under it
    const qreal icon = 64;
    for (AThing &a : things) {
        if (a.group) continue;
        if (a.junction) {
            a.size = QSizeF(16, 16);
            continue;
        }
        const QSizeF ts = textSize(a.title.isEmpty() ? a.id : a.title, kSmall, o);
        a.size = QSizeF(std::max(icon + 16, ts.width() + 8), icon + 6 + ts.height());
    }
    // Chains from the outside in (for edges between groups)
    auto chainOf = [&](int i, bool asGroup) {
        QList<int> chain;
        int c = asGroup ? things[i].parent : i;
        int guard = 0;
        while (c >= 0 && guard++ <= kMaxDepth + 1) {
            chain.prepend(c);
            c = things[c].parent;
        }
        return chain;
    };
    struct Step { int a, b; QPoint d; };
    QHash<int, QList<Step>> steps;   // container (-1 the root) → edges between its members
    for (const AEdge &ed : std::as_const(edges)) {
        const QList<int> ca = chainOf(byId.value(ed.a), ed.groupA), cb = chainOf(byId.value(ed.b), ed.groupB);
        int i = 0;
        while (i < ca.size() && i < cb.size() && ca[i] == cb[i]) ++i;
        if (i >= ca.size() || i >= cb.size()) continue;
        const int container = i == 0 ? -1 : ca[i - 1];
        const QPoint v = sideDir(ed.sa) - sideDir(ed.sb);
        QPoint d(v.x() > 0 ? 1 : v.x() < 0 ? -1 : 0, v.y() > 0 ? 1 : v.y() < 0 ? -1 : 0);
        if (d.isNull()) d = QPoint(0, 1);
        steps[container] << Step{ca[i], cb[i], d};
    }
    // Each container's members on a grid, placed by the sides their edges join
    QHash<int, QList<int>> members;
    for (int i = 0; i < things.size(); ++i) members[things[i].parent] << i;
    QHash<int, QHash<int, QRectF>> local;   // container → member → box (content coordinates)
    QHash<int, QRectF> content;
    QHash<int, qreal> titleRoom;
    const qreal gapX = 90, gapY = 70, padG = 24;
    std::function<void(int, int)> layoutIn = [&](int c, int depth) {
        const QList<int> ms = members.value(c);
        for (int m : ms)
            if (things[m].group && depth < kMaxDepth + 2) layoutIn(m, depth + 1);
        QHash<int, QPoint> cell;
        QSet<qint64> used;
        auto keyOf = [](QPoint p) { return (qint64(p.x()) << 32) ^ quint32(p.y()); };
        auto freeNear = [&](QPoint from, QPoint d) {
            for (int k = 1; k < 64; ++k) {
                const QPoint q = from + d * k;
                if (!used.contains(keyOf(q))) return q;
            }
            for (int rad = 1; rad < 200; ++rad)
                for (int dx = -rad; dx <= rad; ++dx)
                    for (int dy = -rad; dy <= rad; ++dy) {
                        const QPoint q = from + d + QPoint(dx, dy);
                        if (!used.contains(keyOf(q))) return q;
                    }
            return from + QPoint(100000, 0);
        };
        const QList<Step> st = steps.value(c);
        QHash<int, QList<int>> touching;
        for (int k = 0; k < st.size(); ++k) {
            touching[st[k].a] << k;
            touching[st[k].b] << k;
        }
        int maxX = -1;
        for (int m : ms) {
            if (cell.contains(m)) continue;
            const QPoint start(maxX + 1, 0);
            const QPoint at = used.contains(keyOf(start)) ? freeNear(start, QPoint(1, 0)) : start;
            cell.insert(m, at);
            used.insert(keyOf(at));
            maxX = std::max(maxX, at.x());
            QList<int> queue{m};
            int head = 0;
            while (head < queue.size() && head < 100000) {
                const int u = queue[head++];
                for (int k : touching.value(u)) {
                    const Step &sp = st[k];
                    const int v = sp.a == u ? sp.b : sp.a;
                    if (cell.contains(v)) continue;
                    const QPoint d = sp.a == u ? sp.d : -sp.d;
                    const QPoint want = cell.value(u) + d;
                    const QPoint at2 = used.contains(keyOf(want)) ? freeNear(cell.value(u), d) : want;
                    cell.insert(v, at2);
                    used.insert(keyOf(at2));
                    maxX = std::max(maxX, at2.x());
                    queue << v;
                }
            }
        }
        // Columns and rows as wide and tall as what's in them
        QList<int> xs, ys;
        for (auto i = cell.begin(); i != cell.end(); ++i) {
            xs << i.value().x();
            ys << i.value().y();
        }
        std::sort(xs.begin(), xs.end());
        xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
        std::sort(ys.begin(), ys.end());
        ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
        QList<qreal> colW(xs.size(), 0), rowH(ys.size(), 0);
        auto sizeOf = [&](int m) { return things[m].size; };
        for (auto i = cell.begin(); i != cell.end(); ++i) {
            const int cx = int(std::lower_bound(xs.begin(), xs.end(), i.value().x()) - xs.begin());
            const int cy = int(std::lower_bound(ys.begin(), ys.end(), i.value().y()) - ys.begin());
            colW[cx] = std::max(colW[cx], sizeOf(i.key()).width());
            rowH[cy] = std::max(rowH[cy], sizeOf(i.key()).height());
        }
        QList<qreal> colX, rowY;
        qreal x = 0, y = 0;
        for (qreal w : std::as_const(colW)) {
            colX << x;
            x += w + gapX;
        }
        for (qreal h : std::as_const(rowH)) {
            rowY << y;
            y += h + gapY;
        }
        QHash<int, QRectF> boxes;
        QRectF all;
        for (auto i = cell.begin(); i != cell.end(); ++i) {
            const int cx = int(std::lower_bound(xs.begin(), xs.end(), i.value().x()) - xs.begin());
            const int cy = int(std::lower_bound(ys.begin(), ys.end(), i.value().y()) - ys.begin());
            const QSizeF sz = sizeOf(i.key());
            const QRectF b(colX[cx] + (colW[cx] - sz.width()) / 2, rowY[cy] + (rowH[cy] - sz.height()) / 2, sz.width(), sz.height());
            boxes.insert(i.key(), b);
            all = all.isNull() ? b : all.united(b);
        }
        local.insert(c, boxes);
        content.insert(c, all);
        if (c >= 0) {
            AThing &g = things[c];
            const QString t = g.title.isEmpty() ? g.id : g.title;
            const QSizeF ts = textSize(t, kLabel, o);
            const qreal top = std::max<qreal>(ts.height(), 26) + 18;
            titleRoom.insert(c, top);
            const QSizeF in = all.isNull() ? QSizeF(120, 40) : all.size();
            g.size = QSizeF(std::max(in.width() + 2 * padG, ts.width() + 2 * padG + 34), in.height() + top + padG);
        }
    };
    layoutIn(-1, 0);
    QHash<int, QRectF> placedBox;
    std::function<void(int, QPointF, int)> placeIn = [&](int c, QPointF origin, int depth) {
        const QRectF all = content.value(c);
        const QHash<int, QRectF> boxes = local.value(c);
        for (auto i = boxes.begin(); i != boxes.end(); ++i) {
            const QRectF b = i.value().translated(origin - (all.isNull() ? QPointF() : all.topLeft()));
            placedBox.insert(i.key(), b);
            if (things[i.key()].group && depth < kMaxDepth + 2) {
                const qreal top = titleRoom.value(i.key());
                const QRectF ic = content.value(i.key());
                const qreal inW = ic.isNull() ? 0 : ic.width();
                placeIn(i.key(), b.topLeft() + QPointF((b.width() - inW) / 2, top), depth + 1);
            }
        }
    };
    placeIn(-1, QPointF(0, 0), 0);

    // Groups first (outer ones under inner ones), then services, then edges
    QList<int> groups;
    for (int i = 0; i < things.size(); ++i)
        if (things[i].group && placedBox.contains(i)) groups << i;
    auto depthOf = [&](int i) { return int(chainOf(i, false).size()); };
    std::stable_sort(groups.begin(), groups.end(), [&](int a, int b) { return depthOf(a) < depthOf(b); });
    QHash<QString, QRectF> boxes;
    QHash<QString, Item> mainOf;
    QList<QRectF> obstacles;
    for (int gi : std::as_const(groups)) {
        const AThing &g = things[gi];
        const QRectF b = placedBox.value(gi);
        const QString key = QStringLiteral("g:") + g.id;
        Item frame = box(Type::Rect, key, b);
        frame.e.dash = Dash::Dashed;
        frame.e.round = true;
        frame.e.width = 1.5;
        frame.line = g.line;
        frame.lines = g.lines;
        frame.groupKey = key;
        r.items << frame;
        boxes.insert(key, b);
        qreal x = b.left() + 12;
        if (!g.icon.isEmpty()) {
            Item ic = box(Type::Symbol, key + QStringLiteral("/icon"), QRectF(x, b.top() + 8, 28, 28));
            ic.e.symbol = symbolForIcon(g.icon);
            ic.e.width = 1.5;
            ic.groupKey = key;
            r.items << ic;
            x += 34;
        }
        const QString t = g.title.isEmpty() ? g.id : g.title;
        Item tt = words(key + QStringLiteral("/title"), QPointF(x, b.top() + 8), t, o, kLabel);
        tt.line = g.line;
        tt.labelFrom = g.titleFrom;
        tt.labelTo = g.titleTo;
        tt.lines = {g.line};
        tt.groupKey = key;
        r.items << tt;
    }
    int services = 0;
    for (int i = 0; i < things.size(); ++i) {
        const AThing &a = things[i];
        if (a.group || !placedBox.contains(i)) continue;
        const QRectF b = placedBox.value(i);
        const QString key = QStringLiteral("n:") + a.id;
        if (a.junction) {
            Item j = box(Type::Ellipse, key, b);
            j.e.fillKind = Fill::Solid;
            j.e.fill = kInk;
            j.styled = true;
            j.line = a.line;
            j.lines = a.lines;
            r.items << j;
            boxes.insert(key, b);
            mainOf.insert(key, j);
            continue;
        }
        ++services;
        Item sym = box(Type::Symbol, key, QRectF(b.center().x() - icon / 2, b.top(), icon, icon));
        sym.e.symbol = symbolForIcon(a.icon);
        sym.line = a.line;
        sym.lines = a.lines;
        sym.groupKey = key;
        r.items << sym;
        boxes.insert(key, sym.e.box);
        mainOf.insert(key, sym);
        obstacles << sym.e.box;
        const QString t = a.title.isEmpty() ? a.id : a.title;
        const QSizeF ts = textSize(t, kSmall, o);
        Item tt = words(key + QStringLiteral("/title"), QPointF(b.center().x() - ts.width() / 2, b.top() + icon + 6), t, o, kSmall);
        tt.line = a.line;
        tt.labelFrom = a.titleFrom;
        tt.labelTo = a.titleTo;
        tt.lines = {a.line};
        tt.groupKey = key;
        r.items << tt;
        obstacles << tt.e.box;
    }
    QHash<QString, int> seen;
    for (const AEdge &ed : std::as_const(edges)) {
        const AThing &ta = things[byId.value(ed.a)], &tb = things[byId.value(ed.b)];
        const QString fk = ed.groupA && ta.parent >= 0 ? QStringLiteral("g:") + things[ta.parent].id : QStringLiteral("n:") + ed.a;
        const QString tk = ed.groupB && tb.parent >= 0 ? QStringLiteral("g:") + things[tb.parent].id : QStringLiteral("n:") + ed.b;
        if (!boxes.contains(fk) || !boxes.contains(tk)) continue;
        const QString pair = ed.a + QLatin1Char('>') + ed.b;
        const int k = seen.value(pair, 0);
        seen.insert(pair, k + 1);
        Item it = arrow(QStringLiteral("e:%1#%2").arg(pair).arg(k), fk, tk, ed.label, ed.headA || ed.headB);
        if (ed.headA && ed.headB) it.e.ends = Ends::Both;
        else if (ed.headA) {
            it.e.headStart = QStringLiteral("arrow");
            it.e.headEnd = QStringLiteral("none");
        }
        it.fromAt = mainOf.contains(fk) ? snapSide(mainOf.value(fk), sideAt(ed.sa), true) : sideAt(ed.sa);
        it.toAt = mainOf.contains(tk) ? snapSide(mainOf.value(tk), sideAt(ed.sb), true) : sideAt(ed.sb);
        it.line = ed.line;
        it.labelFrom = ed.labelFrom;
        it.labelTo = ed.labelTo;
        it.lines = {ed.line};
        r.items << it;
    }
    titleFromSource(s, r, o, title, titleLine);
    uniqueKeys(r.items);
    QStringList parts;
    if (services) parts << counted(services, tr("%1 service"), tr("%1 services"));
    if (!groups.isEmpty()) parts << counted(int(groups.size()), tr("%1 group"), tr("%1 groups"));
    if (!edges.isEmpty()) parts << counted(int(edges.size()), tr("%1 edge"), tr("%1 edges"));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateArchitecture()
{
    return QStringLiteral(
        "architecture-beta\n"
        "    %% How a Zirah release reaches a USB stick\n"
        "    group build(cloud)[Build machine]\n"
        "    service repo(server)[Git repo] in build\n"
        "    service vm(server)[Lima VM] in build\n"
        "    service images(database)[Images] in build\n"
        "    service mirror(internet)[Download mirror]\n"
        "    service maker(server)[USB Maker]\n"
        "    service stick(disk)[USB stick]\n"
        "    repo:R --> L:vm\n"
        "    vm:R --> L:images\n"
        "    images:B --> T:mirror\n"
        "    mirror:L --> R:maker\n"
        "    maker:L --> R:stick\n");
}

// ---- requirement diagrams ---------------------------------------------------------------------------

namespace
{
struct RThing {
    QString name, kind;         // kind: the keyword (requirement, element…)
    bool element = false;
    QString id, text, risk, verify, type, docref;
    int line = -1, nameFrom = -1, nameTo = -1, closeLine = -1;
    QList<int> lines;
    bool declared = false;
};

struct RRel {
    QString from, to, type;
    int line = -1, typeFrom = -1, typeTo = -1;
};

QString kindTitle(const QString &k)
{
    if (k == QLatin1String("requirement")) return QObject::tr("Requirement");
    if (k == QLatin1String("functionalRequirement")) return QObject::tr("Functional Requirement");
    if (k == QLatin1String("interfaceRequirement")) return QObject::tr("Interface Requirement");
    if (k == QLatin1String("performanceRequirement")) return QObject::tr("Performance Requirement");
    if (k == QLatin1String("physicalRequirement")) return QObject::tr("Physical Requirement");
    if (k == QLatin1String("designConstraint")) return QObject::tr("Design Constraint");
    return QObject::tr("Element");
}

QString capitalised(QString s)
{
    s = s.trimmed();
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s;
}

// A name: an id, or words in quotes
int nameEnd(const QString &t, int p)
{
    if (p < t.size() && t[p] == QLatin1Char('"')) {
        const int c = int(t.indexOf(QLatin1Char('"'), p + 1));
        return c < 0 ? p : c + 1;
    }
    return idEnd(t, p);
}
}

Result readRequirement(const Source &s, const Options &o)
{
    Result r;
    Graph g;
    QList<RThing> things;
    QHash<QString, int> byName;
    QList<RRel> rels;
    Styles styles;
    bool capped = false;
    static const QStringList kinds = {"requirement", "functionalRequirement", "interfaceRequirement", "performanceRequirement",
                                      "physicalRequirement", "designConstraint", "element"};
    static const QStringList relTypes = {"contains", "copies", "derives", "satisfies", "verifies", "refines", "traces"};
    auto thingFor = [&](const QString &name, int line) -> int {
        int i = byName.value(name, -1);
        if (i < 0) {
            if (things.size() >= kMaxNodes) {
                capped = true;
                return -1;
            }
            RThing t;
            t.name = name;
            t.line = line;
            i = int(things.size());
            things << t;
            byName.insert(name, i);
        }
        if (things[i].lines.isEmpty() || things[i].lines.last() != line) things[i].lines << line;
        return i;
    };

    int inside = -1;   // reading the fields of this one
    for (int li = s.header + 1; li < s.count() && li >= 1; ++li) {
        if (r.diagnostics.size() > 400) break;
        if (inside < 0 && skipAccessibility(s, li)) continue;
        const QList<Stmt> sts = splitLine(s.code[li], li + 1, false);
        if (sts.isEmpty()) continue;
        const Stmt &st = sts.first();
        const QString &t = st.t;
        const int n = int(t.size());
        if (inside >= 0) {
            RThing &th = things[inside];
            th.lines << st.line;
            if (t == QLatin1String("}")) {
                th.closeLine = st.line;
                inside = -1;
                continue;
            }
            const int colon = int(t.indexOf(QLatin1Char(':')));
            if (colon <= 0) {
                r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: fields are written name: value, like: risk: high"));
                continue;
            }
            const QString key = t.left(colon).trimmed().toLower();
            const QString value = cleanLabel(t.mid(colon + 1));
            if (key == QLatin1String("id")) th.id = value;
            else if (key == QLatin1String("text")) th.text = value;
            else if (key == QLatin1String("risk")) {
                const QString v = value.toLower();
                if (v != QLatin1String("low") && v != QLatin1String("medium") && v != QLatin1String("high"))
                    r.diagnostics << problem(st.line, st.col + colon + 1, n - colon - 1, tr("Risk is low, medium or high, like: risk: high"));
                th.risk = capitalised(v);
            } else if (key == QLatin1String("verifymethod")) {
                const QString v = value.toLower();
                static const QStringList methods = {"analysis", "inspection", "test", "demonstration"};
                if (!methods.contains(v))
                    r.diagnostics << problem(st.line, st.col + colon + 1, n - colon - 1,
                                             tr("The way to check it is analysis, inspection, test or demonstration, like: verifymethod: test"));
                th.verify = capitalised(v);
            } else if (key == QLatin1String("type")) th.type = value;
            else if (key == QLatin1String("docref")) th.docref = value;
            else r.diagnostics << skipped(st.line, st.col, colon, tr("Skipped: Whiteboard doesn’t know the field “%1”.").arg(t.left(colon).trimmed()));
            continue;
        }
        const QString w = leadingWord(t);
        if (w == QLatin1String("direction")) {
            const QString d = t.mid(w.size()).trimmed().toUpper();
            const bool known = d == QLatin1String("TB") || d == QLatin1String("TD") || d == QLatin1String("BT") || d == QLatin1String("LR") || d == QLatin1String("RL");
            if (!known) r.diagnostics << problem(st.line, st.col, n, tr("The direction can be TB, TD, BT, LR or RL, like: direction LR"));
            else g.dir = Layout::directionFrom(d);
            continue;
        }
        if (w == QLatin1String("click") || w == QLatin1String("href")) {
            r.diagnostics << skipped(st.line, st.col, n, linksSkipped());
            continue;
        }
        if (styles.read(st, r.diagnostics)) continue;
        if (kinds.contains(w) && n > w.size() && t[w.size()].isSpace()) {
            int p = skipSpaces(t, int(w.size()));
            const int e = nameEnd(t, p);
            if (e == p) {
                r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p), tr("%1 needs a name, like: %1 boot_fast {").arg(w));
                continue;
            }
            const QString name = cleanLabel(t.mid(p, e - p));
            int q = skipSpaces(t, e);
            QString cls;
            if (t.mid(q, 3) == QLatin1String(":::")) {
                int c = q + 3;
                while (c < n && (wordChar(t[c]) || t[c] == QLatin1Char('-'))) ++c;
                cls = t.mid(q + 3, c - q - 3);
                q = skipSpaces(t, c);
            }
            if (q >= n || t[q] != QLatin1Char('{')) {
                r.diagnostics << problem(st.line, st.col + q, std::max(1, n - q), tr("Open its fields with {, like: %1 %2 {").arg(w, name));
                continue;
            }
            const int i = thingFor(name, st.line);
            if (i < 0) continue;
            RThing &th = things[i];
            if (th.declared) {
                r.diagnostics << problem(st.line, st.col + p, e - p, tr("“%1” is already written above. Give each one its own name.").arg(name));
                continue;
            }
            th.declared = true;
            th.kind = w;
            th.element = w == QLatin1String("element");
            th.line = st.line;
            th.nameFrom = st.col + p;
            th.nameTo = st.col + e;
            if (!cls.isEmpty()) styles.addClass(name, cls);
            if (skipSpaces(t, q + 1) < n && t.mid(q + 1).trimmed() == QLatin1String("}")) {
                th.closeLine = st.line;
                continue;
            }
            inside = i;
            continue;
        }
        // Relations: a - satisfies -> b, b <- copies - a
        {
            const int e = nameEnd(t, 0);
            if (e > 0) {
                const QString left = cleanLabel(t.left(e));
                int p = skipSpaces(t, e);
                bool backwards = false;
                if (t.mid(p, 2) == QLatin1String("<-")) {
                    backwards = true;
                    p += 2;
                } else if (p < n && t[p] == QLatin1Char('-')) {
                    ++p;
                } else {
                    const QString rest = t.mid(p);
                    if (rest.startsWith(QLatin1String(":::"))) {
                        int c = p + 3;
                        while (c < n && (wordChar(t[c]) || t[c] == QLatin1Char('-'))) ++c;
                        const int i = thingFor(left, st.line);
                        if (i >= 0) styles.addClass(left, t.mid(p + 3, c - p - 3));
                        continue;
                    }
                    r.diagnostics << problem(st.line, st.col + p, std::max(1, n - p),
                                             tr("Mermaid doesn’t know what this means. Write a requirement, an element, or a relation like: app - satisfies -> boot_fast"));
                    continue;
                }
                p = skipSpaces(t, p);
                int te = p;
                while (te < n && t[te].isLetter()) ++te;
                const QString type = t.mid(p, te - p);
                if (!relTypes.contains(type.toLower())) {
                    r.diagnostics << problem(st.line, st.col + p, std::max(1, te - p),
                                             tr("“%1” isn’t a relation Mermaid knows. Use contains, copies, derives, satisfies, verifies, refines or traces.").arg(type));
                    continue;
                }
                int q = skipSpaces(t, te);
                const QString closer = backwards ? QStringLiteral("-") : QStringLiteral("->");
                if (t.mid(q, closer.size()) != closer) {
                    r.diagnostics << problem(st.line, st.col + q, std::max(1, n - q),
                                             backwards ? tr("Finish the relation with -, like: boot_fast <- satisfies - app")
                                                       : tr("Finish the relation with ->, like: app - satisfies -> boot_fast"));
                    continue;
                }
                q = skipSpaces(t, q + int(closer.size()));
                const int e2 = nameEnd(t, q);
                if (e2 == q) {
                    r.diagnostics << problem(st.line, st.col + std::max(0, q - 1), 1, tr("The relation has nothing after it. Add a name, like: app - satisfies -> boot_fast"));
                    continue;
                }
                const QString right = cleanLabel(t.mid(q, e2 - q));
                if (rels.size() >= kMaxEdges) {
                    capped = true;
                    continue;
                }
                RRel rel;
                rel.from = backwards ? right : left;
                rel.to = backwards ? left : right;
                rel.type = type.toLower();
                rel.line = st.line;
                rel.typeFrom = st.col + p;
                rel.typeTo = st.col + te;
                if (thingFor(rel.from, st.line) < 0 || thingFor(rel.to, st.line) < 0) continue;
                rels << rel;
                continue;
            }
        }
        r.diagnostics << problem(st.line, st.col, n, tr("Mermaid doesn’t know what this means. Write a requirement, an element, or a relation like: app - satisfies -> boot_fast"));
    }
    if (inside >= 0) r.diagnostics << problem(things[inside].line, 0, 0, tr("“%1” opens its fields with { but never closes them. Add a line with } after them.").arg(things[inside].name));
    if (capped) r.diagnostics << skipped(s.header + 1, 0, 0, tr("Only the first %1 boxes and %2 relations are drawn.").arg(kMaxNodes).arg(kMaxEdges));
    if (!r.ok()) return r;

    int reqs = 0, elems = 0;
    for (const RThing &th : std::as_const(things)) {
        const QString key = QStringLiteral("n:") + th.name;
        Item shape = box(Type::Rect, key, QRectF());
        if (th.declared && !th.element) {
            shape.e.fillKind = Fill::Solid;
            shape.e.fill = QColor("#E9D5FF");
            shape.styled = true;
            ++reqs;
        } else if (th.declared) {
            ++elems;
        }
        QList<Row> rows;
        if (th.declared) {
            Row k;
            k.part = QStringLiteral("kind");
            k.text = QStringLiteral("«%1»").arg(kindTitle(th.kind));
            rows << k;
        }
        Row nm;
        nm.part = QStringLiteral("name");
        nm.text = th.name;
        nm.size = kLabel;
        nm.line = th.line;
        // The name is how relations refer to it: renaming one place would break them
        rows << nm;
        QStringList fields;
        if (!th.element) {
            if (!th.id.isEmpty()) fields << tr("Id: %1").arg(th.id);
            if (!th.text.isEmpty()) fields << tr("Text: %1").arg(th.text);
            if (!th.risk.isEmpty()) fields << tr("Risk: %1").arg(th.risk);
            if (!th.verify.isEmpty()) fields << tr("Verification: %1").arg(th.verify);
        } else {
            if (!th.type.isEmpty()) fields << tr("Type: %1").arg(th.type);
            if (!th.docref.isEmpty()) fields << tr("Doc ref: %1").arg(th.docref);
        }
        if (!fields.isEmpty()) {
            Row d;
            d.part = QStringLiteral("divider");
            d.divider = true;
            rows << d;
            Row f;
            f.part = QStringLiteral("fields");
            QStringList wrapped;
            for (const QString &x : std::as_const(fields)) wrapped << wrapText(x, kSmall, o, 250);
            f.text = wrapped.join(QLatin1Char('\n'));
            f.centred = false;
            rows << f;
        }
        GNode gn;
        gn.key = key;
        gn.items = stacked(shape, rows, o, 170, 16, 10, 12, &gn.size);
        Item &main = gn.items[0];
        main.line = th.line;
        main.lines = th.lines;
        for (int l : styles.linesOf.value(th.name))
            if (!main.lines.contains(l)) main.lines << l;
        const Css css = styles.styleFor(th.name);
        if (css.any())
            for (Item &it : gn.items) applyCss(it, css, it.key == key);
        g.add(gn);
    }
    QHash<QString, int> seen;
    for (const RRel &rel : std::as_const(rels)) {
        const QString pair = rel.from + QLatin1Char('>') + rel.to;
        const int k = seen.value(pair, 0);
        seen.insert(pair, k + 1);
        GEdge ge;
        const bool contains = rel.type == QLatin1String("contains");
        ge.item = arrow(QStringLiteral("e:%1#%2").arg(pair).arg(k), QStringLiteral("n:") + rel.from, QStringLiteral("n:") + rel.to,
                        QStringLiteral("«%1»").arg(rel.type), !contains);
        if (contains) {
            ge.item.e.headStart = QStringLiteral("circle");
            ge.item.e.headEnd = QStringLiteral("none");
        } else {
            ge.item.e.dash = Dash::Dashed;
        }
        ge.item.line = rel.line;
        ge.item.labelFrom = -1;
        ge.item.lines = {rel.line};
        ge.layFrom = QStringLiteral("n:") + rel.from;
        ge.layTo = QStringLiteral("n:") + rel.to;
        g.edges << ge;
    }
    g.rankGap = 70;
    emitGraph(g, r, o);
    titleFromSource(s, r, o, Words(), -1);
    uniqueKeys(r.items);
    QStringList parts;
    if (reqs) parts << counted(reqs, tr("%1 requirement"), tr("%1 requirements"));
    if (elems) parts << counted(elems, tr("%1 element"), tr("%1 elements"));
    if (!rels.isEmpty()) parts << counted(int(rels.size()), tr("%1 relation"), tr("%1 relations"));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateRequirement()
{
    return QStringLiteral(
        "requirementDiagram\n"
        "    requirement signed_boot {\n"
        "        id: 1\n"
        "        text: \"Zirah boots only signed images\"\n"
        "        risk: high\n"
        "        verifymethod: test\n"
        "    }\n"
        "    functionalRequirement checked_write {\n"
        "        id: 1.1\n"
        "        text: \"USB Maker checks the image before writing\"\n"
        "        risk: medium\n"
        "        verifymethod: demonstration\n"
        "    }\n"
        "    element usb_maker {\n"
        "        type: \"Rust app\"\n"
        "    }\n"
        "    element qemu_run {\n"
        "        type: \"Test run\"\n"
        "        docref: \"scripts/run.sh\"\n"
        "    }\n"
        "    usb_maker - satisfies -> checked_write\n"
        "    checked_write - derives -> signed_boot\n"
        "    qemu_run - verifies -> signed_boot\n");
}

// ---- C4 diagrams ---------------------------------------------------------------------------------

namespace
{
struct CArg {
    QString key;            // $name for keyword arguments
    QString value;
    int from = -1, to = -1; // in the statement (quotes included)
};

struct CCall {
    QString name;
    QList<CArg> args;
    bool opens = false;     // followed by {
    int end = 0;
    QString error;
    int errorAt = -1, errorLen = 0;
};

CCall readCall(const QString &t)
{
    CCall c;
    const int n = int(t.size());
    int p = 0;
    while (p < n && wordChar(t[p])) ++p;
    c.name = t.left(p);
    p = skipSpaces(t, p);
    if (p >= n || t[p] != QLatin1Char('(')) {
        c.error = QStringLiteral("noparen");
        c.errorAt = p;
        return c;
    }
    ++p;
    for (int guard = 0; guard < 200; ++guard) {
        p = skipSpaces(t, p);
        if (p >= n) {
            c.error = QObject::tr("The ( after %1 never closes. Add ) at the end, like: %1(alias, \"Label\")").arg(c.name);
            c.errorAt = 0;
            c.errorLen = n;
            return c;
        }
        if (t[p] == QLatin1Char(')')) {
            ++p;
            break;
        }
        CArg a;
        if (t[p] == QLatin1Char('$')) {
            int e = p + 1;
            while (e < n && wordChar(t[e])) ++e;
            a.key = t.mid(p + 1, e - p - 1);
            p = skipSpaces(t, e);
            if (p < n && t[p] == QLatin1Char('=')) p = skipSpaces(t, p + 1);
        }
        if (p < n && t[p] == QLatin1Char('"')) {
            const int close = int(t.indexOf(QLatin1Char('"'), p + 1));
            if (close < 0) {
                c.error = QObject::tr("The words start with \" but never end. Add a \" after them, like: %1(alias, \"Label\")").arg(c.name);
                c.errorAt = p;
                c.errorLen = n - p;
                return c;
            }
            a.value = t.mid(p + 1, close - p - 1);
            a.from = p;
            a.to = close + 1;
            p = close + 1;
        } else {
            int e = p;
            while (e < n && t[e] != QLatin1Char(',') && t[e] != QLatin1Char(')') && t[e] != QLatin1Char('"')) ++e;
            if (e < n && t[e] == QLatin1Char('"')) {
                c.error = QObject::tr("Put a comma between the parts, like: %1(alias, \"Label\", \"Words\")").arg(c.name);
                c.errorAt = e;
                c.errorLen = 1;
                return c;
            }
            int b = e;
            while (b > p && t[b - 1].isSpace()) --b;
            a.value = t.mid(p, b - p);
            a.from = p;
            a.to = b;
            p = e;
        }
        c.args << a;
        p = skipSpaces(t, p);
        if (p < n && t[p] == QLatin1Char(',')) {
            ++p;
            continue;
        }
        if (p < n && t[p] == QLatin1Char(')')) {
            ++p;
            break;
        }
        c.error = QObject::tr("Put a comma between the parts, like: %1(alias, \"Label\", \"Words\")").arg(c.name);
        c.errorAt = p;
        c.errorLen = std::max(1, n - p);
        return c;
    }
    p = skipSpaces(t, p);
    if (p < n && t[p] == QLatin1Char('{')) {
        c.opens = true;
        ++p;
    }
    c.end = p;
    return c;
}

struct CElem {
    QString alias, label, techn, descr, base;   // base: person, system, container, component
    bool ext = false, db = false, queue = false;
    int boundary = -1;
    int line = -1, labelFrom = -1, labelTo = -1;
    QList<int> lines;
};

struct CBound {
    QString alias, label, type;
    bool deployment = false;
    int parent = -1;
    int line = -1, labelFrom = -1, labelTo = -1;
    QList<int> lines;
    QString path;
};

struct CRel {
    QString from, to, label, techn;
    bool both = false;
    enum Hint { None, Up, Down, Left, Right, Back } hint = None;
    int line = -1, labelFrom = -1, labelTo = -1;
};
}

Result readC4(const Source &s, const Options &o)
{
    Result r;
    Graph g;
    QList<CElem> elems;
    QList<CBound> bounds;
    QHash<QString, int> elemOf, boundOf;
    QList<CRel> rels;
    QList<int> open;
    int pendingOpen = -1;   // a boundary whose { is on the next line
    int overDepth = 0;
    Words title;
    int titleLine = -1;
    bool capped = false;

    for (int li = s.header + 1; li < s.count() && li >= 1; ++li) {
        if (r.diagnostics.size() > 400) break;
        if (skipAccessibility(s, li)) continue;
        const QList<Stmt> sts = splitLine(s.code[li], li + 1, false);
        if (sts.isEmpty()) continue;
        const Stmt &st = sts.first();
        const QString &t = st.t;
        const int n = int(t.size());
        if (t == QLatin1String("{")) {
            if (pendingOpen >= 0) {
                open << pendingOpen;
                bounds[pendingOpen].lines << st.line;
                pendingOpen = -1;
            } else {
                r.diagnostics << problem(st.line, st.col, 1, tr("A { opens a boundary. Write it after one, like: System_Boundary(app, \"Zirah\") {"));
            }
            continue;
        }
        pendingOpen = -1;
        if (t == QLatin1String("}")) {
            if (overDepth > 0) --overDepth;
            else if (open.isEmpty()) r.diagnostics << problem(st.line, st.col, 1, tr("There’s no boundary to close here. Remove this }."));
            else {
                bounds[open.last()].lines << st.line;
                open.removeLast();
            }
            continue;
        }
        const QString w = leadingWord(t);
        if (w == QLatin1String("title")) {
            title = restAfter(st, 5);
            titleLine = st.line;
            continue;
        }
        if (w == QLatin1String("click") || w == QLatin1String("href")) {
            r.diagnostics << skipped(st.line, st.col, n, linksSkipped());
            continue;
        }
        const CCall c = readCall(t);
        if (c.error == QLatin1String("noparen")) {
            r.diagnostics << problem(st.line, st.col, n, tr("Mermaid doesn’t know what this means. C4 lines look like: Person(sam, \"Sam\")"));
            continue;
        }
        if (!c.error.isEmpty()) {
            r.diagnostics << problem(st.line, st.col + c.errorAt, c.errorLen, c.error);
            continue;
        }
        if (c.end < n && t.mid(c.end).trimmed() != QLatin1String("}"))
            r.diagnostics << skipped(st.line, st.col + c.end, n - c.end, tr("Skipped: Whiteboard doesn’t know “%1” here.").arg(t.mid(c.end).trimmed()));
        // Positional and keyword arguments
        QStringList pos;
        QList<CArg> posArgs;
        QHash<QString, CArg> kw;
        for (const CArg &a : c.args) {
            if (a.key.isEmpty()) {
                pos << a.value;
                posArgs << a;
            } else {
                kw.insert(a.key.toLower(), a);
            }
        }
        if (c.name.startsWith(QLatin1String("Update")) || c.name.startsWith(QLatin1String("Add")) || c.name.startsWith(QLatin1String("Lay_"))
            || c.name.startsWith(QLatin1String("SHOW_")) || c.name.startsWith(QLatin1String("HIDE_"))) {
            r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: %1 — Whiteboard draws C4 in the board’s own look and layout.").arg(c.name));
            continue;
        }
        if (kw.contains(QStringLiteral("link"))) r.diagnostics << skipped(st.line, st.col, n, linksSkipped());
        for (auto i = kw.begin(); i != kw.end(); ++i) {
            static const QStringList used = {"label", "descr", "techn", "type", "link"};
            if (!used.contains(i.key()))
                r.diagnostics << skipped(st.line, st.col + i.value().from, std::max(1, i.value().to - i.value().from),
                                         tr("Skipped: $%1 isn’t drawn on the board.").arg(i.value().key));
        }
        auto arg = [&](int i, const QString &key) -> CArg {
            if (kw.contains(key)) return kw.value(key);
            return i < posArgs.size() ? posArgs[i] : CArg();
        };
        const QString name = c.name;
        // Elements: Person, System(Db|Queue)(_Ext), Container…, Component…
        QString base;
        bool ext = false, db = false, queue = false;
        {
            QString x = name;
            if (x.endsWith(QLatin1String("_Ext"))) {
                ext = true;
                x.chop(4);
            }
            for (const QString &b : {QStringLiteral("Person"), QStringLiteral("System"), QStringLiteral("Container"), QStringLiteral("Component")}) {
                if (x == b) base = b.toLower();
                else if (x == b + QLatin1String("Db") && b != QLatin1String("Person")) {
                    base = b.toLower();
                    db = true;
                } else if (x == b + QLatin1String("Queue") && b != QLatin1String("Person")) {
                    base = b.toLower();
                    queue = true;
                }
            }
        }
        if (!base.isEmpty()) {
            if (pos.size() < 2 && !kw.contains(QStringLiteral("label"))) {
                r.diagnostics << problem(st.line, st.col, n, tr("%1 needs a short name and words, like: %1(sam, \"Sam\")").arg(name));
                continue;
            }
            const QString alias = pos.value(0).trimmed();
            if (elemOf.contains(alias) || boundOf.contains(alias)) {
                r.diagnostics << problem(st.line, st.col + posArgs[0].from, std::max(1, posArgs[0].to - posArgs[0].from),
                                         tr("“%1” is already used. Give each one its own short name.").arg(alias));
                continue;
            }
            if (elems.size() >= kMaxNodes) {
                capped = true;
                continue;
            }
            CElem e;
            e.alias = alias;
            e.base = base;
            e.ext = ext;
            e.db = db;
            e.queue = queue;
            const CArg label = arg(1, QStringLiteral("label"));
            e.label = cleanLabel(label.value);
            e.labelFrom = label.from < 0 ? -1 : st.col + label.from;
            e.labelTo = label.to < 0 ? -1 : st.col + label.to;
            const bool hasTechn = base == QLatin1String("container") || base == QLatin1String("component");
            if (hasTechn) {
                e.techn = cleanLabel(arg(2, QStringLiteral("techn")).value);
                e.descr = cleanLabel(arg(3, QStringLiteral("descr")).value);
            } else {
                e.descr = cleanLabel(arg(2, QStringLiteral("descr")).value);
            }
            e.boundary = open.isEmpty() ? -1 : open.last();
            e.line = st.line;
            e.lines << st.line;
            elemOf.insert(alias, int(elems.size()));
            elems << e;
            continue;
        }
        static const QStringList boundaryNames = {"Boundary", "Enterprise_Boundary", "System_Boundary", "Container_Boundary"};
        static const QStringList nodeNames = {"Node", "Node_L", "Node_R", "Deployment_Node", "Deployment_Node_L", "Deployment_Node_R"};
        if (boundaryNames.contains(name) || nodeNames.contains(name)) {
            if (pos.size() < 2 && !kw.contains(QStringLiteral("label"))) {
                r.diagnostics << problem(st.line, st.col, n, tr("%1 needs a short name and words, like: %1(app, \"Zirah\") {").arg(name));
                continue;
            }
            if (open.size() >= kMaxDepth) {
                if (overDepth++ == 0)
                    r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: boundaries more than %1 deep are left out; what’s in them is drawn in the %1th.").arg(kMaxDepth));
                if (!c.opens) --overDepth;
                continue;
            }
            const QString alias = pos.value(0).trimmed();
            if (elemOf.contains(alias) || boundOf.contains(alias)) {
                r.diagnostics << problem(st.line, st.col + posArgs[0].from, std::max(1, posArgs[0].to - posArgs[0].from),
                                         tr("“%1” is already used. Give each one its own short name.").arg(alias));
                continue;
            }
            if (bounds.size() >= kMaxNodes) {
                capped = true;
                continue;
            }
            CBound b;
            b.alias = alias;
            const CArg label = arg(1, QStringLiteral("label"));
            b.label = cleanLabel(label.value);
            b.labelFrom = label.from < 0 ? -1 : st.col + label.from;
            b.labelTo = label.to < 0 ? -1 : st.col + label.to;
            b.deployment = nodeNames.contains(name);
            if (name == QLatin1String("Enterprise_Boundary")) b.type = tr("Enterprise");
            else if (name == QLatin1String("System_Boundary")) b.type = tr("System");
            else if (name == QLatin1String("Container_Boundary")) b.type = tr("Container");
            else b.type = cleanLabel(arg(2, QStringLiteral("type")).value);
            b.parent = open.isEmpty() ? -1 : open.last();
            b.line = st.line;
            b.lines << st.line;
            const int i = int(bounds.size());
            boundOf.insert(alias, i);
            bounds << b;
            if (c.opens) open << i;
            else pendingOpen = i;
            continue;
        }
        if (name == QLatin1String("RelIndex") || name.startsWith(QLatin1String("Rel")) || name.startsWith(QLatin1String("BiRel"))) {
            const bool indexed = name == QLatin1String("RelIndex");
            const int at = indexed ? 1 : 0;
            if (pos.size() < at + 2) {
                r.diagnostics << problem(st.line, st.col, n, tr("%1 needs where it starts and ends, like: Rel(sam, app, \"Uses\")").arg(name));
                continue;
            }
            QString x = name;
            CRel rel;
            if (x.startsWith(QLatin1String("Bi"))) {
                rel.both = true;
                x = x.mid(2);
            }
            static const QHash<QString, CRel::Hint> hints = {
                {"Rel", CRel::None}, {"RelIndex", CRel::None}, {"Rel_U", CRel::Up}, {"Rel_Up", CRel::Up}, {"Rel_D", CRel::Down},
                {"Rel_Down", CRel::Down}, {"Rel_L", CRel::Left}, {"Rel_Left", CRel::Left}, {"Rel_R", CRel::Right},
                {"Rel_Right", CRel::Right}, {"Rel_Back", CRel::Back}, {"Rel_Neighbor", CRel::Right}, {"Rel_Back_Neighbor", CRel::Back}};
            if (!hints.contains(x)) {
                r.diagnostics << skipped(st.line, st.col, int(name.size()), tr("Skipped: Whiteboard doesn’t know “%1”.").arg(name));
                continue;
            }
            rel.hint = hints.value(x);
            rel.from = pos.value(at).trimmed();
            rel.to = pos.value(at + 1).trimmed();
            const CArg label = arg(at + 2, QStringLiteral("label"));
            rel.label = cleanLabel(label.value);
            if (indexed && !pos.value(0).trimmed().isEmpty()) rel.label = pos.value(0).trimmed() + QStringLiteral(": ") + rel.label;
            else {
                rel.labelFrom = label.from < 0 ? -1 : st.col + label.from;
                rel.labelTo = label.to < 0 ? -1 : st.col + label.to;
            }
            rel.techn = cleanLabel(arg(at + 3, QStringLiteral("techn")).value);
            rel.line = st.line;
            if (rels.size() >= kMaxEdges) {
                capped = true;
                continue;
            }
            rels << rel;
            continue;
        }
        if (name.startsWith(QLatin1String("Update")) || name.startsWith(QLatin1String("Add")) || name.startsWith(QLatin1String("Lay_"))
            || name.startsWith(QLatin1String("SHOW_")) || name.startsWith(QLatin1String("HIDE_"))) {
            r.diagnostics << skipped(st.line, st.col, n, tr("Skipped: %1 — Whiteboard draws C4 in the board’s own look and layout.").arg(name));
            continue;
        }
        r.diagnostics << skipped(st.line, st.col, int(name.size()), tr("Skipped: Whiteboard doesn’t know “%1”.").arg(name));
    }
    for (int b : std::as_const(open))
        r.diagnostics << problem(bounds[b].line, 0, 0, tr("This boundary opens with { but never closes. Add a line with } after what’s in it."));
    if (capped) r.diagnostics << skipped(s.header + 1, 0, 0, tr("Only the first %1 shapes and %2 arrows are drawn.").arg(kMaxNodes).arg(kMaxEdges));
    if (!r.ok()) return r;

    // Boundaries are clusters
    for (int i = 0; i < bounds.size(); ++i) {
        QStringList chain;
        int c = i, guard = 0;
        while (c >= 0 && guard++ <= kMaxDepth + 1) {
            chain.prepend(QStringLiteral("b%1").arg(c));
            c = bounds[c].parent;
        }
        bounds[i].path = chain.join(QLatin1Char('/'));
    }
    for (const CBound &b : std::as_const(bounds)) {
        GCluster c;
        c.key = QStringLiteral("b:") + b.alias;
        c.path = b.path;
        c.parentPath = b.parent >= 0 ? bounds[b.parent].path : QString();
        c.rect = box(Type::Rect, c.key, QRectF());
        c.rect.e.round = true;
        c.rect.e.width = 1.5;
        if (!b.deployment) c.rect.e.dash = Dash::Dashed;
        c.rect.line = b.line;
        c.rect.lines = b.lines;
        c.title = b.type.isEmpty() ? b.label : QStringLiteral("%1 [%2]").arg(b.label, b.type);
        c.titleLine = b.line;
        if (b.type.isEmpty()) {
            c.titleFrom = b.labelFrom;
            c.titleTo = b.labelTo;
        }
        c.titleLines = {b.line};
        g.clusters << c;
    }
    int people = 0, systems = 0, containers = 0, components = 0;
    for (const CElem &e : std::as_const(elems)) {
        const QString key = QStringLiteral("n:") + e.alias;
        const bool person = e.base == QLatin1String("person");
        Item shape = box(e.db ? Type::Symbol : Type::Rect, key, QRectF());
        if (e.db) shape.e.symbol = QStringLiteral("database");
        shape.e.round = !e.db;
        shape.e.fillKind = Fill::Solid;
        shape.e.fill = e.ext ? QColor("#E2E8F0") : QColor("#BFDBFE");
        shape.styled = true;
        QList<Row> rows;
        Row k;
        k.part = QStringLiteral("kind");
        QString kind = e.base;
        if (e.db) kind += tr(" database");
        if (e.queue) kind += tr(" queue");
        k.text = QStringLiteral("«%1»").arg(e.ext ? tr("external %1").arg(kind) : kind);
        rows << k;
        Row nm;
        nm.part = QStringLiteral("name");
        nm.text = e.label.isEmpty() ? e.alias : e.label;
        nm.size = kLabel;
        nm.line = e.line;
        nm.from = e.labelFrom;
        nm.to = e.labelTo;
        nm.gapBefore = 2;
        rows << nm;
        if (!e.techn.isEmpty()) {
            Row tc;
            tc.part = QStringLiteral("techn");
            tc.text = QStringLiteral("[%1]").arg(e.techn);
            rows << tc;
        }
        if (!e.descr.isEmpty()) {
            const QStringList lines = wrapText(e.descr, kSmall, o, 210).split(QLatin1Char('\n'));
            for (int i = 0; i < lines.size() && i < 8; ++i) {
                Row d;
                d.part = QStringLiteral("descr%1").arg(i);
                d.text = lines[i];
                d.gapBefore = i == 0 ? 8 : 0;
                rows << d;
            }
        }
        GNode gn;
        gn.key = key;
        if (e.db) {
            const qreal content = rowsHeight(rows, o);
            const qreal h = (content + 8) / 0.56;
            gn.items = stacked(shape, rows, o, 210, 34, h * 0.32, h * 0.14, &gn.size);
        } else {
            gn.items = stacked(shape, rows, o, 200, 18, person ? 20 : 12, 14, &gn.size, person ? 18 : 0);
        }
        if (person) {
            const qreal d = 36;
            Item head = box(Type::Ellipse, key + QStringLiteral("/head"), QRectF(gn.size.width() / 2 - d / 2, 0, d, d));
            head.e.fillKind = Fill::Solid;
            head.e.fill = shape.e.fill;
            head.styled = true;
            head.groupKey = key;
            gn.items << head;
            ++people;
        } else if (e.base == QLatin1String("container")) {
            ++containers;
        } else if (e.base == QLatin1String("component")) {
            ++components;
        } else {
            ++systems;
        }
        gn.items[0].line = e.line;
        gn.items[0].lines = e.lines;
        gn.cluster = e.boundary >= 0 ? bounds[e.boundary].path : QString();
        g.add(gn);
    }
    auto keyOf = [&](const QString &alias) {
        if (elemOf.contains(alias)) return QStringLiteral("n:") + alias;
        if (boundOf.contains(alias)) return QStringLiteral("b:") + alias;
        return QString();
    };
    auto layKey = [&](const QString &alias) {
        if (elemOf.contains(alias)) return QStringLiteral("n:") + alias;
        if (boundOf.contains(alias)) return QStringLiteral("#cl:") + bounds[boundOf.value(alias)].path;
        return QString();
    };
    QHash<QString, int> seen;
    int arrows = 0;
    for (const CRel &rel : std::as_const(rels)) {
        const QString fk = keyOf(rel.from), tk = keyOf(rel.to);
        if (fk.isEmpty() || tk.isEmpty()) {
            r.diagnostics << skipped(rel.line, 0, 0, tr("Skipped: there’s nothing called “%1”.").arg(fk.isEmpty() ? rel.from : rel.to));
            continue;
        }
        const QString pair = rel.from + QLatin1Char('>') + rel.to;
        const int k = seen.value(pair, 0);
        seen.insert(pair, k + 1);
        QString label = rel.label;
        if (!rel.techn.isEmpty()) label += QStringLiteral("\n[%1]").arg(rel.techn);
        GEdge ge;
        const bool back = rel.hint == CRel::Back;
        ge.item = arrow(QStringLiteral("e:%1#%2").arg(pair).arg(k), back ? tk : fk, back ? fk : tk, wrapText(label, kSmall, o, 200));
        if (rel.both) ge.item.e.ends = Ends::Both;
        ge.item.e.dash = Dash::Dashed;
        ge.item.line = rel.line;
        ge.item.labelFrom = rel.techn.isEmpty() ? rel.labelFrom : -1;
        ge.item.labelTo = rel.techn.isEmpty() ? rel.labelTo : -1;
        ge.item.lines = {rel.line};
        ge.layFrom = layKey(rel.from);
        ge.layTo = layKey(rel.to);
        if (rel.hint == CRel::Up || rel.hint == CRel::Back) std::swap(ge.layFrom, ge.layTo);
        if (rel.hint == CRel::Left || rel.hint == CRel::Right) ge.minLen = 0;
        g.edges << ge;
        ++arrows;
    }
    g.rankGap = 80;
    g.nodeGap = 50;
    emitGraph(g, r, o);
    titleFromSource(s, r, o, title, titleLine);
    uniqueKeys(r.items);
    QStringList parts;
    if (people) parts << counted(people, tr("%1 person"), tr("%1 people"));
    if (systems) parts << counted(systems, tr("%1 system"), tr("%1 systems"));
    if (containers) parts << counted(containers, tr("%1 container"), tr("%1 containers"));
    if (components) parts << counted(components, tr("%1 component"), tr("%1 components"));
    if (!bounds.isEmpty()) parts << counted(int(bounds.size()), tr("%1 boundary"), tr("%1 boundaries"));
    if (arrows) parts << counted(arrows, tr("%1 relation"), tr("%1 relations"));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateC4()
{
    return QStringLiteral(
        "C4Container\n"
        "    title Screenshot and Whiteboard on Zirah\n"
        "    Person(sam, \"Sam\", \"Uses a Zirah laptop\")\n"
        "    System_Boundary(desktop, \"Zirah desktop\") {\n"
        "        Container(shot, \"Screenshot\", \"Qt 6\", \"Captures and marks up the screen\")\n"
        "        Container(board, \"Whiteboard\", \"Qt 6\", \"Boards, shapes and Mermaid\")\n"
        "        ContainerDb(boards, \"Boards folder\", \"fxboard files\", \"Every saved board\")\n"
        "    }\n"
        "    System_Ext(firefox, \"Firefox\", \"Opens what Sam shares\")\n"
        "    Rel(sam, shot, \"Presses Print Screen\")\n"
        "    Rel(shot, board, \"Sends the picture\", \"D-Bus\")\n"
        "    Rel(board, boards, \"Saves to\")\n"
        "    Rel(sam, firefox, \"Shares a board with\")\n");
}

}
