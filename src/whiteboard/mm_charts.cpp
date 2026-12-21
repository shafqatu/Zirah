// Mermaid readers: Charts: pie, quadrant, XY, sankey, radar, treemap and packet.
//
// Charts are drawn with the board's own shapes: wedges, areas and ribbons are
// polygons, bars, cells and fields rectangles, axes, ticks and spokes lines,
// chart lines pen strokes, points ellipses and every word a text. Each chart
// is one group, so it moves as one; its slices, bars, points, cells and
// fields keep keys from the text, so renaming or deleting one on the board
// edits the text. Colours are the board's soft fills (a chart's own) with ink
// outlines, plus only what the text itself says (point styles, classDef).
#include "mermaid.h"

#include <QHash>
#include <QObject>
#include <QPolygonF>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace Wb::Mermaid
{
namespace
{
const QString kChart = QStringLiteral("chart");
const QColor kInk(0x1E, 0x29, 0x3B);
const QColor kMuted(0x64, 0x74, 0x8B);
constexpr qreal kTiny = 13;    // bit numbers, values beside names
constexpr double kPi = 3.14159265358979323846;

QString tr(const char *s) { return QObject::tr(s); }

// "1 slice", "4 slices"
QString count(qsizetype n, const char *one, const char *many)
{
    return QString::number(n) + QLatin1Char(' ') + (n == 1 ? tr(one) : tr(many));
}

// ---- colours ----------------------------------------------------------------------------

QColor cycle(const QList<QColor> &c, int i)
{
    const int n = int(c.size());
    return c[((i % n) + n) % n];
}

// Fills: the board's soft colours, then stronger ones
QColor softFill(int i)
{
    static const QList<QColor> c = {QColor("#BFDBFE"), QColor("#BBF7D0"), QColor("#FDE68A"), QColor("#FECACA"),
                                    QColor("#E9D5FF"), QColor("#E2E8F0"), QColor("#93C5FD"), QColor("#86EFAC"),
                                    QColor("#FCD34D"), QColor("#FCA5A5"), QColor("#D8B4FE"), QColor("#CBD5E1")};
    return cycle(c, i);
}

// See-through areas (sankey ribbons, radar curves): the same hues, deeper
QColor midFill(int i)
{
    static const QList<QColor> c = {QColor("#3B82F6"), QColor("#22C55E"), QColor("#F59E0B"), QColor("#EF4444"),
                                    QColor("#A855F7"), QColor("#64748B"), QColor("#2563EB"), QColor("#16A34A"),
                                    QColor("#D97706"), QColor("#DC2626"), QColor("#9333EA"), QColor("#475569")};
    return cycle(c, i);
}

// Chart lines and curve outlines
QColor strongInk(int i)
{
    static const QList<QColor> c = {QColor("#2563EB"), QColor("#16A34A"), QColor("#D97706"), QColor("#DC2626"),
                                    QColor("#9333EA"), QColor("#475569"), QColor("#1D4ED8"), QColor("#15803D"),
                                    QColor("#B45309"), QColor("#B91C1C"), QColor("#7E22CE"), QColor("#334155")};
    return cycle(c, i);
}

QColor paler(const QColor &c, qreal k)
{
    return QColor::fromRgbF(float(c.redF() + (1 - c.redF()) * k), float(c.greenF() + (1 - c.greenF()) * k),
                            float(c.blueF() + (1 - c.blueF()) * k));
}

// ---- diagnostics --------------------------------------------------------------------------

// Messages quote the text; very long words and messages are shortened so they stay readable
QString tidy(QString msg)
{
    static const QRegularExpression longWord(QStringLiteral("\\S{48,}"));
    QRegularExpressionMatch m;
    int from = 0;
    while ((m = longWord.match(msg, from)).hasMatch()) {
        const QString w = m.captured(0);
        const QString shortened = w.left(30) + QStringLiteral("…") + w.right(8);
        msg.replace(m.capturedStart(), m.capturedLength(), shortened);
        from = int(m.capturedStart() + shortened.size());
    }
    if (msg.size() > 360) msg = msg.left(240) + QStringLiteral(" … ") + msg.right(110);
    return msg;
}

// A mistake: nothing new is drawn (index is 0-based, as in Source)
void problem(Result &r, int index, int col, int len, const QString &msg)
{
    r.diagnostics << Diagnostic{index + 1, std::max(0, col), std::max(0, len), true, tidy(msg)};
}

// A line (or part of one) that's skipped or worth a word: the rest still draws
void note(Result &r, int index, int col, int len, const QString &msg)
{
    r.diagnostics << Diagnostic{index + 1, std::max(0, col), std::max(0, len), false, tidy(msg)};
}

// ---- reading lines ------------------------------------------------------------------------

int skipSpaces(const QString &l, int i)
{
    while (i < l.size() && l[i].isSpace()) ++i;
    return i;
}

int endOf(const QString &l)
{
    int e = int(l.size());
    while (e > 0 && l[e - 1].isSpace()) --e;
    return e;
}

bool wordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-'); }

// `w` at column `at`, as a whole word
bool keywordAt(const QString &l, int at, QLatin1String w)
{
    if (at < 0 || at + int(w.size()) > l.size()) return false;
    if (QStringView(l).sliced(at, w.size()).compare(w) != 0) return false;
    const int e = at + int(w.size());
    return e >= l.size() || !wordChar(l[e]);
}

// Where a quoted text starting at `at` ends (after its closing quote); -1 when it never does
int quoteEnd(const QString &l, int at)
{
    const QChar q = l[at];
    for (int i = at + 1; i < l.size(); ++i) {
        if (l[i] == QLatin1Char('\\') && i + 1 < l.size()) {
            ++i;
            continue;
        }
        if (l[i] == q) return i + 1;
    }
    return -1;
}

bool isQuote(QChar c) { return c == QLatin1Char('"') || c == QLatin1Char('\''); }

// "-->" (two or more dashes and >) from `from` on: its start, and its end in *end
int arrowAt(const QString &l, int from, int *end)
{
    for (int i = std::max(0, from); i + 2 < l.size(); ++i) {
        if (l[i] != QLatin1Char('-') || l[i + 1] != QLatin1Char('-')) continue;
        int j = i + 2;
        while (j < l.size() && l[j] == QLatin1Char('-')) ++j;
        if (j < l.size() && l[j] == QLatin1Char('>')) {
            *end = j + 1;
            return i;
        }
        i = j - 1;
    }
    return -1;
}

// The first `c` after `open` that isn't inside "quotes"
int closingAt(const QString &l, int open, QChar c)
{
    bool quoted = false;
    for (int k = open + 1; k < l.size(); ++k) {
        if (l[k] == QLatin1Char('"')) quoted = !quoted;
        else if (!quoted && l[k] == c) return k;
    }
    return -1;
}

int outsideQuotes(const QString &l, QChar c, int from, int to)
{
    bool quoted = false;
    for (int k = std::max(0, from); k < to && k < l.size(); ++k) {
        if (l[k] == QLatin1Char('"')) quoted = !quoted;
        else if (!quoted && l[k] == c) return k;
    }
    return -1;
}

// Comma-separated parts of [from, to), trimmed, with their columns ("quoted, parts" kept whole)
struct Piece {
    QString text;
    int from = 0, to = 0;
};

QList<Piece> splitList(const QString &l, int from, int to)
{
    QList<Piece> out;
    to = std::min<int>(to, int(l.size()));
    int start = from;
    bool quoted = false;
    for (int k = from; k <= to; ++k) {
        if (k < to && l[k] == QLatin1Char('"')) quoted = !quoted;
        if (k == to || (!quoted && l[k] == QLatin1Char(','))) {
            int a = start;
            while (a < k && l[a].isSpace()) ++a;
            int b = k;
            while (b > a && l[b - 1].isSpace()) --b;
            out << Piece{l.mid(a, b - a), a, b};
            start = k + 1;
            if (out.size() >= 2000) break;
        }
    }
    return out;
}

// A plain decimal number (sign, digits, one dot): no exponents, nothing huge
bool number(QStringView t, double *out)
{
    t = t.trimmed();
    if (t.isEmpty() || t.size() > 32) return false;
    int i = (t[0] == QLatin1Char('+') || t[0] == QLatin1Char('-')) ? 1 : 0;
    bool digit = false, dot = false;
    for (int k = i; k < t.size(); ++k) {
        const QChar c = t[k];
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9')) digit = true;
        else if (c == QLatin1Char('.') && !dot) dot = true;
        else return false;
    }
    if (!digit) return false;
    QString s = t.toString();
    if (s.startsWith(QLatin1Char('+'))) s.remove(0, 1);
    bool ok = false;
    const double v = s.toDouble(&ok);
    if (!ok || !std::isfinite(v) || std::abs(v) > 1e15) return false;
    *out = v;
    return true;
}

// "12", "12.5", "-0.25"
QString num(double v, int decimals = 2)
{
    if (!std::isfinite(v)) return QStringLiteral("0");
    QString s = QString::number(v, 'f', std::clamp(decimals, 0, 6));
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    if (s == QLatin1String("-0")) s = QStringLiteral("0");
    return s;
}

// "12,345.5"
QString grouped(double v)
{
    QString s = num(v);
    const bool negative = s.startsWith(QLatin1Char('-'));
    if (negative) s.remove(0, 1);
    int dot = int(s.indexOf(QLatin1Char('.')));
    if (dot < 0) dot = int(s.size());
    for (int i = dot - 3; i > 0; i -= 3) s.insert(i, QLatin1Char(','));
    return negative ? QLatin1Char('-') + s : s;
}

// A round step for about `target` ticks over `range`: 1, 2 or 5 × 10ⁿ
double niceStep(double range, int target)
{
    if (!(range > 0) || !std::isfinite(range)) return 1;
    const double raw = range / std::max(1, target);
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double f = raw / mag;
    return (f < 1.5 ? 1 : f < 3 ? 2 : f < 7 ? 5 : 10) * mag;
}

int decimalsFor(double step) { return std::clamp(int(-std::floor(std::log10(step) + 1e-9)), 0, 6); }

// Words on a line between columns [from, to), trimmed, cleaned of quotes and Mermaid's marks
struct Words {
    QString text;
    int index = -1, from = -1, to = -1;   // 0-based line; columns cover the words (quotes too)
};

Words wordsIn(const QString &l, int index, int from, int to)
{
    Words w;
    from = skipSpaces(l, std::max(0, from));
    to = std::min<int>(to, int(l.size()));
    while (to > from && l[to - 1].isSpace()) --to;
    if (to <= from) return w;
    w.text = cleanLabel(l.mid(from, to - from));
    w.index = index;
    w.from = from;
    w.to = to;
    return w;
}

// `title …` with "title" at column `at`
Words titleAt(const Source &s, int index, int at) { return wordsIn(s.code[index], index, at + 5, endOf(s.code[index])); }

// accTitle and accDescr are read quietly; a { … } description may run over several lines
bool accessibility(const Source &s, int &i)
{
    const QString &l = s.code[i];
    const int a = skipSpaces(l, 0);
    if (keywordAt(l, a, QLatin1String("accTitle"))) return true;
    if (!keywordAt(l, a, QLatin1String("accDescr"))) return false;
    const int b = skipSpaces(l, a + 8);
    if (b < l.size() && l[b] == QLatin1Char('{'))
        while (!s.code[i].contains(QLatin1Char('}')) && i + 1 < s.count()) ++i;
    return true;
}

QString uniqueKey(QSet<QString> &used, const QString &base)
{
    QString k = base;
    for (int n = 2; used.contains(k); ++n) k = base + QLatin1Char('#') + QString::number(n);
    used.insert(k);
    return k;
}

// ---- building items -------------------------------------------------------------------------

// Ties an item to its words in the text (renaming) and its line (deleting)
void tie(Item &it, const Words &w)
{
    if (w.index < 0) return;
    it.line = w.index + 1;
    it.labelFrom = w.from;
    it.labelTo = w.to;
    it.lines = {w.index + 1};
}

void tieLine(Item &it, int index)
{
    if (index < 0) return;
    it.line = index + 1;
    it.lines = {index + 1};
}

// Words placed by a point: `align` says which side of the words the point is on
Item wordsAt(const QString &key, const QString &text, QPointF at, Qt::Alignment align, const Options &o, qreal size)
{
    Item it = words(key, QPointF(), text, o, size);
    const QSizeF sz = it.e.box.size();
    qreal x = at.x(), y = at.y();
    if (align & Qt::AlignHCenter) x -= sz.width() / 2;
    else if (align & Qt::AlignRight) x -= sz.width();
    if (align & Qt::AlignVCenter) y -= sz.height() / 2;
    else if (align & Qt::AlignBottom) y -= sz.height();
    it.e.box.moveTopLeft(QPointF(x, y));
    return it;
}

// Words turned a quarter to the left (reading upwards), centred on a point
Item turnedWords(const QString &key, const QString &text, QPointF centre, const Options &o, qreal size)
{
    Item it = words(key, QPointF(), text, o, size);
    it.e.box.moveCenter(centre);
    it.e.angle = -90;
    return it;
}

// A polygon through points in diagram coordinates (stored as fractions of its box)
Item polygon(const QString &key, const QList<QPointF> &pts)
{
    Item it;
    it.key = key;
    it.e.type = Type::Polygon;
    QRectF b = QPolygonF(pts).boundingRect();
    if (b.width() < 1) b.adjust(-0.5, 0, 0.5, 0);
    if (b.height() < 1) b.adjust(0, -0.5, 0, 0.5);
    for (const QPointF &p : pts) it.e.points << QPointF((p.x() - b.x()) / b.width(), (p.y() - b.y()) / b.height());
    while (it.e.points.size() < 3) it.e.points << (it.e.points.isEmpty() ? QPointF(0.5, 0.5) : it.e.points.last());
    it.e.box = b;
    return it;
}

Item filledRect(const QString &key, const QRectF &b, const QColor &fill, const QString &label = QString(), qreal size = kLabel)
{
    Item it = box(Type::Rect, key, b.normalized(), label, size);
    if (fill.isValid()) {
        it.e.fillKind = Fill::Solid;
        it.e.fill = fill;
    }
    return it;
}

// A soft line under the chart (gridlines, rings)
Item faintLine(const QString &key, QPointF a, QPointF b)
{
    Item it = line(key, a, b);
    it.e.stroke = kMuted;
    it.e.width = 1;
    it.e.opacity = 0.4;
    return it;
}

// Fill without an outline: the outline comes from other shapes (a pie's rim, a frame)
void fillOnly(Item &it, const QColor &fill, qreal opacity = 1)
{
    it.e.fillKind = Fill::Solid;
    it.e.fill = fill;
    it.e.stroke = QColor(0, 0, 0, 0);
    it.e.opacity = opacity;
}

// Plain words on Text items don't wrap: break them into lines no wider than `width`
QString wrapWords(const QString &text, qreal size, const Options &o, qreal width)
{
    if (width <= 0 || textSize(text, size, o).width() <= width) return text;
    const QStringList ws = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (ws.size() > 60) return text;
    QStringList out;
    QString cur;
    for (const QString &w : ws) {
        const QString t = cur.isEmpty() ? w : cur + QLatin1Char(' ') + w;
        if (cur.isEmpty() || textSize(t, size, o).width() <= width) cur = t;
        else {
            out << cur;
            cur = w;
        }
    }
    if (!cur.isEmpty()) out << cur;
    return out.join(QLatin1Char('\n'));
}

qreal longestWord(const QString &text, qreal size, const Options &o)
{
    qreal w = 0;
    const QStringList ws = text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (int i = 0; i < ws.size() && i < 40; ++i) w = std::max(w, textSize(ws[i], size, o).width());
    return w;
}

// How much room the drawing takes (turned words counted as turned)
QRectF extent(const QList<Item> &items)
{
    QRectF b;
    for (const Item &it : items) {
        QRectF ib = isBoxType(it.e.type) ? it.e.box : QPolygonF(it.e.points).boundingRect();
        if (isBoxType(it.e.type) && std::abs(std::fmod(std::abs(it.e.angle), 180.0) - 90) < 1)
            ib = QRectF(ib.center().x() - ib.height() / 2, ib.center().y() - ib.width() / 2, ib.height(), ib.width());
        b = b.isNull() ? ib : b.united(ib);
    }
    return b;
}

// The title above the drawing (a title line, or front matter's), and everything in one group
void finish(Result &r, const Source &s, const Words &title, const Options &o)
{
    const QString text = title.text.isEmpty() ? s.title : title.text;
    if (!text.isEmpty()) {
        const QRectF b = extent(r.items);
        Item t = words(QStringLiteral("title"), QPointF(), text, o, kTitle);
        t.e.box.moveTopLeft(QPointF(b.left(), b.top() - t.e.box.height() - 20));
        tie(t, title);
        r.items << t;
        r.title = text;
    }
    for (Item &it : r.items)
        if (it.groupKey.isEmpty()) it.groupKey = kChart;
}

// The kind's word on the header line, and where what follows it starts
int afterKindWord(const QString &l)
{
    int p = skipSpaces(l, 0);
    while (p < l.size() && wordChar(l[p])) ++p;
    if (p < l.size() && l[p] == QLatin1Char(':')) ++p;    // radar-beta:
    return skipSpaces(l, p);
}

// The header line with nothing after the kind (a note when there is)
void plainHeader(Result &r, const Source &s, const QString &kind)
{
    const QString &l = s.code[s.header];
    const int p = afterKindWord(l), e = endOf(l);
    if (p < e) note(r, s.header, p, e - p, tr("Skipped: nothing goes after %1 on its line; put it on the next line.").arg(kind));
}
}

// ==== Pie ====================================================================================

Result readPie(const Source &s, const Options &o)
{
    Result r;
    Words title;
    bool showData = false;
    struct Slice {
        Words name;
        double value = 0;
        QString shown;
    };
    QList<Slice> slices;
    QSet<QString> names;
    // pie [showData] [title …]
    {
        const QString &l = s.code[s.header];
        int p = afterKindWord(l);
        if (keywordAt(l, p, QLatin1String("showData"))) {
            showData = true;
            p = skipSpaces(l, p + 8);
        }
        if (keywordAt(l, p, QLatin1String("title"))) title = titleAt(s, s.header, p);
        else if (p < endOf(l))
            note(r, s.header, p, endOf(l) - p, tr("Skipped: after pie only showData and a title can follow, like pie showData title Disk use"));
    }
    bool capped = false;
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title"))) {
            title = titleAt(s, i, a);
            continue;
        }
        if (keywordAt(l, a, QLatin1String("showData"))) {
            showData = true;
            continue;
        }
        // "Label" : 42
        Words name;
        int p;
        if (isQuote(l[a])) {
            const int q = quoteEnd(l, a);
            if (q < 0 || q > e) {
                problem(r, i, a, e - a, tr("The name starts with %1 but never ends. Add a %1 after it: \"Files\" : 40").arg(l[a]));
                continue;
            }
            name = wordsIn(l, i, a, q);
            p = skipSpaces(l, q);
        } else {
            const int c = int(l.indexOf(QLatin1Char(':'), a));
            if (c < 0 || c >= e) {
                note(r, i, a, e - a, tr("Skipped: not a slice. A slice is a name in quotes, a colon and a number: \"Files\" : 40"));
                continue;
            }
            name = wordsIn(l, i, a, c);
            p = c;
            note(r, i, a, std::max(1, name.to - a), tr("Mermaid wants slice names in quotes: \"%1\"").arg(name.text));
        }
        if (p >= e || l[p] != QLatin1Char(':')) {
            problem(r, i, p, std::max(1, e - p), tr("A slice needs a colon between its name and its size: \"%1\" : 40").arg(name.text));
            continue;
        }
        const int v = skipSpaces(l, p + 1);
        if (v >= e) {
            problem(r, i, p, 1, tr("“%1” has no size. Add a number after the colon: \"%1\" : 40").arg(name.text));
            continue;
        }
        const QString token = l.mid(v, e - v);
        double value = 0;
        if (!number(token, &value)) {
            problem(r, i, v, e - v, tr("“%1” isn't a number. Give the slice a size like 40 or 12.5").arg(token));
            continue;
        }
        if (value < 0) {
            problem(r, i, v, e - v, tr("A slice can't be negative. Use 0 or more: \"%1\" : %2").arg(name.text, num(-value)));
            continue;
        }
        if (names.contains(name.text)) {
            note(r, i, name.from, name.to - name.from, tr("Skipped: “%1” is already a slice; the first one counts.").arg(name.text));
            continue;
        }
        if (slices.size() >= 300) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first 300 slices are drawn."));
            capped = true;
            continue;
        }
        names.insert(name.text);
        slices << Slice{name, value, token.trimmed()};
    }

    // The pie: slices clockwise from 12 o'clock in the text's order (as Mermaid);
    // slices under 1% are only in the key, as in Mermaid
    const qreal R = 150;
    const QPointF c(R, R);
    double total = 0;
    for (const Slice &sl : slices) total += sl.value;
    QList<int> drawn;
    double drawnSum = 0;
    for (int k = 0; k < slices.size(); ++k)
        if (total > 0 && slices[k].value / total * 100 >= 1) {
            drawn << k;
            drawnSum += slices[k].value;
        }
    auto at = [&](double turn, qreal radius) {
        const double a = turn * 2 * kPi;
        return QPointF(c.x() + radius * std::sin(a), c.y() - radius * std::cos(a));
    };
    QSet<QString> used;
    QStringList keys;
    for (const Slice &sl : slices) keys << uniqueKey(used, QStringLiteral("n:") + sl.name.text);

    double turn = 0;
    QList<double> starts;
    for (int k : drawn) {
        const double span = slices[k].value / drawnSum;
        Item w;
        if (drawn.size() == 1) w = box(Type::Ellipse, keys[k], QRectF(0, 0, 2 * R, 2 * R));
        else {
            QList<QPointF> pts{c};
            const int steps = std::max(2, int(std::ceil(span * 360 / 5)));
            for (int j = 0; j <= steps; ++j) pts << at(turn + span * j / steps, R);
            w = polygon(keys[k], pts);
        }
        fillOnly(w, softFill(k));
        tie(w, slices[k].name);
        r.items << w;
        starts << turn;
        turn += span;
    }
    // The rim and the cuts between slices
    Item rim = box(Type::Ellipse, QStringLiteral("rim"), QRectF(0, 0, 2 * R, 2 * R));
    if (drawn.isEmpty()) rim.e.dash = Dash::Dashed;
    r.items << rim;
    if (drawn.size() > 1)
        for (int j = 0; j < drawn.size(); ++j) {
            Item cut = line(keys[drawn[j]] + QStringLiteral("/cut"), c, at(starts[j], R));
            tie(cut, slices[drawn[j]].name);
            r.items << cut;
        }
    // Percentages on the slices with room for them
    for (int j = 0; j < drawn.size(); ++j) {
        const int k = drawn[j];
        const double span = slices[k].value / drawnSum;
        const QString pct = QString::number(qRound(slices[k].value / total * 100)) + QLatin1Char('%');
        const qreal tw = textSize(pct, kLabel, o).width();
        if (drawn.size() > 1 && (span < 0.03 || span * 2 * kPi * R * 0.64 < tw + 6)) continue;
        const QPointF p = drawn.size() == 1 ? c : at(starts[j] + span / 2, R * 0.64);
        Item t = wordsAt(keys[k] + QStringLiteral("/pct"), pct, p, Qt::AlignCenter, o, kLabel);
        tieLine(t, slices[k].name.index);
        r.items << t;
    }
    // The key: every slice, with its size when showData
    const qreal sw = 22;
    const qreal rowH = std::max<qreal>(textSize(QStringLiteral("Ag"), kLabel, o).height(), sw) + 10;
    const qreal lx = 2 * R + 56;
    qreal y = R - rowH * slices.size() / 2;
    for (int k = 0; k < slices.size(); ++k) {
        Item sq = filledRect(keys[k] + QStringLiteral("/key"), QRectF(lx, y + (rowH - sw) / 2, sw, sw), softFill(k));
        sq.e.width = 1.5;
        tieLine(sq, slices[k].name.index);
        r.items << sq;
        Item t = wordsAt(keys[k] + QStringLiteral("/label"), slices[k].name.text, QPointF(lx + sw + 12, y + rowH / 2),
                         Qt::AlignLeft | Qt::AlignVCenter, o, kLabel);
        tie(t, slices[k].name);
        r.items << t;
        if (showData) {
            Item v = wordsAt(keys[k] + QStringLiteral("/value"), QLatin1Char('[') + slices[k].shown + QLatin1Char(']'),
                             QPointF(t.e.box.right() + 8, y + rowH / 2), Qt::AlignLeft | Qt::AlignVCenter, o, kLabel);
            v.e.stroke = kMuted;
            tieLine(v, slices[k].name.index);
            r.items << v;
        }
        y += rowH;
    }
    if (slices.isEmpty() && r.ok())
        note(r, s.header, 0, 0, tr("Nothing to draw yet: add a slice on the next line, like \"Files\" : 40"));
    else if (!slices.isEmpty() && drawn.isEmpty())
        note(r, s.header, 0, 0, total > 0 ? tr("Every slice is under 1% of the whole, so they're only in the key (as in Mermaid).")
                                          : tr("Every slice is 0, so the pie is empty."));
    finish(r, s, title, o);
    r.summary = count(slices.size(), "slice", "slices");
    return r;
}

QString templatePie()
{
    return QStringLiteral(
        "pie showData\n"
        "    title Where a Zirah image's space goes (MB)\n"
        "    \"Desktop and apps\" : 520\n"
        "    \"Kernel and firmware\" : 410\n"
        "    \"Drivers\" : 380\n"
        "    \"Firefox\" : 290\n"
        "    \"Language packs\" : 210\n"
        "    \"Fonts and icons\" : 160\n"
        "    \"Everything else\" : 130\n");
}

// ==== Quadrant =================================================================================

namespace
{
struct PointStyle {
    QColor fill, stroke;
    qreal radius = -1, width = -1;
    bool any() const { return fill.isValid() || stroke.isValid() || radius > 0 || width > 0; }
    void over(const PointStyle &o)
    {
        if (o.fill.isValid()) fill = o.fill;
        if (o.stroke.isValid()) stroke = o.stroke;
        if (o.radius > 0) radius = o.radius;
        if (o.width > 0) width = o.width;
    }
};

// radius: 10, color: #ff3300, stroke-color: #10f0f0, stroke-width: 5px
void readPointStyle(Result &r, const QString &l, int index, int from, int to, PointStyle &st)
{
    for (const Piece &pc : splitList(l, from, to)) {
        if (pc.text.isEmpty()) continue;
        const int c = int(pc.text.indexOf(QLatin1Char(':')));
        const QString name = (c < 0 ? pc.text : pc.text.left(c)).trimmed().toLower();
        QString value = c < 0 ? QString() : pc.text.mid(c + 1).trimmed();
        if (name == QLatin1String("radius")) {
            double v = 0;
            if (number(value, &v) && v > 0) st.radius = std::clamp(v, 2.0, 60.0);
            else note(r, index, pc.from, pc.to - pc.from, tr("Skipped: radius takes a number, like radius: 10"));
        } else if (name == QLatin1String("color") || name == QLatin1String("stroke-color")) {
            const QColor col = colourFrom(value);
            if (!col.isValid()) note(r, index, pc.from, pc.to - pc.from, tr("Skipped: “%1” isn't a colour, like #F59E0B").arg(value));
            else if (name == QLatin1String("color")) st.fill = col;
            else st.stroke = col;
        } else if (name == QLatin1String("stroke-width")) {
            if (value.endsWith(QLatin1String("px"))) value.chop(2);
            double v = 0;
            if (number(value, &v) && v > 0) st.width = std::clamp(v, 0.5, 12.0);
            else note(r, index, pc.from, pc.to - pc.from, tr("Skipped: stroke-width takes a size, like stroke-width: 2px"));
        } else {
            note(r, index, pc.from, pc.to - pc.from, tr("Skipped: points take radius, color, stroke-color and stroke-width."));
        }
    }
}
}

Result readQuadrant(const Source &s, const Options &o)
{
    Result r;
    plainHeader(r, s, QStringLiteral("quadrantChart"));
    Words title, xLow, xHigh, yLow, yHigh, quad[4];
    bool xOpen = false, yOpen = false;   // "Low -->": an axis that only points onwards
    QHash<QString, PointStyle> classes;
    struct Point {
        Words name;
        double x = 0, y = 0;
        QString cls;
        int clsFrom = -1;
        PointStyle style;
    };
    QList<Point> points;
    static const char *quadWords[4] = {"quadrant-1", "quadrant-2", "quadrant-3", "quadrant-4"};
    bool capped = false;
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title"))) {
            title = titleAt(s, i, a);
            continue;
        }
        const bool xAxis = keywordAt(l, a, QLatin1String("x-axis")), yAxis = keywordAt(l, a, QLatin1String("y-axis"));
        if (xAxis || yAxis) {
            const int p = a + 6;
            int arrowEnd = 0;
            const int ar = arrowAt(l, p, &arrowEnd);
            const Words lo = wordsIn(l, i, p, ar < 0 ? e : ar);
            const Words hi = ar < 0 ? Words() : wordsIn(l, i, arrowEnd, e);
            (xAxis ? xLow : yLow) = lo;
            (xAxis ? xHigh : yHigh) = hi;
            (xAxis ? xOpen : yOpen) = ar >= 0 && hi.text.isEmpty();
            if (lo.text.isEmpty()) note(r, i, a, e - a, tr("Skipped: the axis needs words, like %1 Low --> High").arg(xAxis ? "x-axis" : "y-axis"));
            continue;
        }
        int qn = -1;
        for (int q = 0; q < 4; ++q)
            if (keywordAt(l, a, QLatin1String(quadWords[q]))) qn = q;
        if (qn >= 0) {
            quad[qn] = wordsIn(l, i, a + 10, e);
            continue;
        }
        if (keywordAt(l, a, QLatin1String("classDef"))) {
            const int p = skipSpaces(l, a + 8);
            int ne = p;
            while (ne < e && !l[ne].isSpace()) ++ne;
            if (ne == p || ne >= e) {
                problem(r, i, a, e - a, tr("A classDef needs a name and styles: classDef hot color: #EF4444, radius: 9"));
                continue;
            }
            const QString name = l.mid(p, ne - p);
            PointStyle st = classes.value(name);
            readPointStyle(r, l, i, ne, e, st);
            classes.insert(name, st);
            continue;
        }
        // A point: Name[:::class]: [x, y] [styles]
        const int open = outsideQuotes(l, QLatin1Char('['), a, e);
        if (open < 0) {
            const int colon = outsideQuotes(l, QLatin1Char(':'), a, e);
            if (colon > a)
                problem(r, i, colon, e - colon, tr("A point needs its place in brackets: %1: [0.3, 0.6]").arg(cleanLabel(l.mid(a, colon - a))));
            else note(r, i, a, e - a, tr("Skipped: not a point. Points look like Screenshot: [0.3, 0.6]"));
            continue;
        }
        int colon = open - 1;
        while (colon > a && l[colon].isSpace()) --colon;
        if (colon <= a || l[colon] != QLatin1Char(':')) {
            problem(r, i, open, 1, tr("A point needs a name and a colon before its place: Screenshot: [0.3, 0.6]"));
            continue;
        }
        Point pt;
        int nameEnd = colon;
        const int clsAt = int(l.indexOf(QLatin1String(":::"), a));
        if (clsAt >= 0 && clsAt < colon) {
            pt.cls = l.mid(clsAt + 3, colon - clsAt - 3).trimmed();
            pt.clsFrom = clsAt;
            nameEnd = clsAt;
        }
        pt.name = wordsIn(l, i, a, nameEnd);
        if (pt.name.text.isEmpty()) {
            problem(r, i, a, open - a, tr("A point needs a name before its place: Screenshot: [0.3, 0.6]"));
            continue;
        }
        const int close = int(l.indexOf(QLatin1Char(']'), open));
        if (close < 0 || close > e) {
            problem(r, i, open, e - open, tr("The place starts with [ but never ends. Add a ] after it: %1: [0.3, 0.6]").arg(pt.name.text));
            continue;
        }
        const QList<Piece> xy = splitList(l, open + 1, close);
        if (xy.size() != 2) {
            problem(r, i, open, close - open + 1, tr("A place is two numbers from 0 to 1, across then up: %1: [0.3, 0.6]").arg(pt.name.text));
            continue;
        }
        bool ok = true;
        double v[2] = {0, 0};
        for (int k = 0; k < 2 && ok; ++k) {
            if (!number(xy[k].text, &v[k])) {
                problem(r, i, xy[k].from, std::max(1, xy[k].to - xy[k].from),
                        xy[k].text.isEmpty() ? tr("A place needs two numbers: [0.3, 0.6]")
                                             : tr("“%1” isn't a number. A place is two numbers from 0 to 1: [0.3, 0.6]").arg(xy[k].text));
                ok = false;
            } else if (v[k] < 0 || v[k] > 1) {
                // 75 was likely meant as 0.75; otherwise the nearest end
                const QString fix = v[k] >= 2 && v[k] <= 100 ? num(v[k] / 100, 4) : num(std::clamp(v[k], 0.0, 1.0));
                problem(r, i, xy[k].from, xy[k].to - xy[k].from,
                        tr("Places go from 0 to 1 on each axis, so %1 is outside. Use a number like %2").arg(xy[k].text, fix));
                ok = false;
            }
        }
        if (!ok) continue;
        pt.x = v[0];
        pt.y = v[1];
        readPointStyle(r, l, i, close + 1, e, pt.style);
        if (points.size() >= 1000) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first 1000 points are drawn."));
            capped = true;
            continue;
        }
        points << pt;
    }
    for (const Point &pt : points)
        if (!pt.cls.isEmpty() && !classes.contains(pt.cls))
            note(r, pt.name.index, pt.clsFrom, int(pt.cls.size()) + 3, tr("Skipped: there's no classDef %1.").arg(pt.cls));

    // Four soft cells: 1 top right, 2 top left, 3 bottom left, 4 bottom right
    const qreal W = 520, H = 440;
    const QRectF cells[4] = {QRectF(W / 2, 0, W / 2, H / 2), QRectF(0, 0, W / 2, H / 2), QRectF(0, H / 2, W / 2, H / 2),
                             QRectF(W / 2, H / 2, W / 2, H / 2)};
    const QColor fills[4] = {QColor("#BBF7D0"), QColor("#BFDBFE"), QColor("#E2E8F0"), QColor("#FDE68A")};
    for (int q = 0; q < 4; ++q) {
        Item cell = box(Type::Rect, QStringLiteral("q:%1").arg(q + 1), cells[q]);
        fillOnly(cell, fills[q], 0.85);
        tie(cell, quad[q]);
        r.items << cell;
    }
    Item frame = box(Type::Rect, QStringLiteral("frame"), QRectF(0, 0, W, H));
    r.items << frame;
    Item midX = line(QStringLiteral("frame/across"), QPointF(0, H / 2), QPointF(W, H / 2));
    Item midY = line(QStringLiteral("frame/up"), QPointF(W / 2, 0), QPointF(W / 2, H));
    midX.e.width = midY.e.width = 1.5;
    r.items << midX << midY;
    for (int q = 0; q < 4; ++q) {
        if (quad[q].text.isEmpty()) continue;
        const QString t = wrapWords(quad[q].text, kLabel, o, cells[q].width() - 28);
        const QPointF p = points.isEmpty() ? cells[q].center() : QPointF(cells[q].center().x(), cells[q].top() + 12);
        Item w = wordsAt(QStringLiteral("q:%1/label").arg(q + 1), t, p, points.isEmpty() ? Qt::AlignCenter : (Qt::AlignHCenter | Qt::AlignTop), o, kLabel);
        tie(w, quad[q]);
        r.items << w;
    }
    // Axis words: below for x, turned on the left for y
    const QString arrow = QStringLiteral(" ⟶");
    if (!xLow.text.isEmpty()) {
        const bool both = !xHigh.text.isEmpty();
        Item lo = wordsAt(QStringLiteral("x:low"), xLow.text + (xOpen ? arrow : QString()), QPointF(both ? W / 4 : 0, H + 12),
                          both ? (Qt::AlignHCenter | Qt::AlignTop) : (Qt::AlignLeft | Qt::AlignTop), o, kLabel);
        tie(lo, xLow);
        r.items << lo;
        if (both) {
            Item hi = wordsAt(QStringLiteral("x:high"), xHigh.text, QPointF(W * 3 / 4, H + 12), Qt::AlignHCenter | Qt::AlignTop, o, kLabel);
            tie(hi, xHigh);
            r.items << hi;
        }
    }
    if (!yLow.text.isEmpty()) {
        const bool both = !yHigh.text.isEmpty();
        const QString lowText = yLow.text + (yOpen ? arrow : QString());
        const QSizeF ls = textSize(lowText, kLabel, o);
        const qreal x = -12 - ls.height() / 2;
        Item lo = turnedWords(QStringLiteral("y:low"), lowText, QPointF(x, both ? H * 3 / 4 : H - ls.width() / 2), o, kLabel);
        tie(lo, yLow);
        r.items << lo;
        if (both) {
            Item hi = turnedWords(QStringLiteral("y:high"), yHigh.text, QPointF(x, H / 4), o, kLabel);
            tie(hi, yHigh);
            r.items << hi;
        }
    }
    // The points, each with its name below it
    QSet<QString> used;
    for (const Point &pt : points) {
        PointStyle st;
        if (!pt.cls.isEmpty()) st.over(classes.value(pt.cls));
        st.over(pt.style);
        const qreal rad = st.radius > 0 ? st.radius : 7;
        const QPointF p(pt.x * W, (1 - pt.y) * H);
        const QString key = uniqueKey(used, QStringLiteral("n:") + pt.name.text);
        Item dot = box(Type::Ellipse, key, QRectF(p.x() - rad, p.y() - rad, 2 * rad, 2 * rad));
        dot.e.fillKind = Fill::Solid;
        dot.e.fill = st.fill.isValid() ? st.fill : QColor("#334155");
        if (st.stroke.isValid()) dot.e.stroke = st.stroke;
        dot.e.width = st.width > 0 ? st.width : 1.5;
        dot.styled = st.any();
        tie(dot, pt.name);
        r.items << dot;
        Item name = wordsAt(key + QStringLiteral("/label"), pt.name.text, QPointF(p.x(), p.y() + rad + 2), Qt::AlignHCenter | Qt::AlignTop, o, kSmall);
        tie(name, pt.name);
        r.items << name;
    }
    finish(r, s, title, o);
    r.summary = count(points.size(), "point", "points");
    return r;
}

QString templateQuadrant()
{
    return QStringLiteral(
        "quadrantChart\n"
        "    title Zirah apps: what to build next\n"
        "    x-axis Little work --> Lots of work\n"
        "    y-axis Nice to have --> Must have\n"
        "    quadrant-1 Plan it well\n"
        "    quadrant-2 Do first\n"
        "    quadrant-3 Maybe later\n"
        "    quadrant-4 Think twice\n"
        "    Screenshot: [0.25, 0.85]\n"
        "    Passwords:::key: [0.8, 0.9]\n"
        "    Downloads: [0.35, 0.65]\n"
        "    USB Maker: [0.55, 0.72]\n"
        "    Weather: [0.18, 0.22]\n"
        "    Mail: [0.85, 0.4] radius: 9, color: #f59e0b\n"
        "    Whiteboard: [0.68, 0.58]\n"
        "    classDef key color: #2563eb, radius: 9\n");
}

// ==== XY chart =================================================================================

Result readXY(const Source &s, const Options &o)
{
    Result r;
    Words title;
    bool horizontal = false;
    struct Axis {
        bool given = false;
        Words title;
        QList<Words> cats;
        bool range = false;
        double lo = 0, hi = 0;
    };
    Axis xa, ya;
    struct Series {
        bool bar = true;
        Words name;
        QList<double> values;
        QStringList labels;
        int index = -1;
    };
    QList<Series> series;
    // xychart-beta [horizontal|vertical]
    {
        const QString &l = s.code[s.header];
        int p = afterKindWord(l);
        if (keywordAt(l, p, QLatin1String("horizontal"))) {
            horizontal = true;
            p = skipSpaces(l, p + 10);
        } else if (keywordAt(l, p, QLatin1String("vertical"))) p = skipSpaces(l, p + 8);
        if (p < endOf(l)) note(r, s.header, p, endOf(l) - p, tr("Skipped: after xychart only horizontal or vertical can follow."));
    }

    // x-axis "title" [a, b, c] | x-axis "title" 1 --> 12 | y-axis "title" 0 --> 100
    auto readAxis = [&](int i, int p, bool categories, Axis &ax) {
        const QString &l = s.code[i];
        const int e = endOf(l);
        const QString word = categories ? QStringLiteral("x-axis") : QStringLiteral("y-axis");
        ax = Axis();
        ax.given = true;
        p = skipSpaces(l, p);
        if (p < e && l[p] == QLatin1Char('"')) {
            const int q = quoteEnd(l, p);
            if (q < 0 || q > e) {
                problem(r, i, p, e - p, tr("The axis title starts with \" but never ends. Add a \" after it: %1 \"Release\"").arg(word));
                return;
            }
            ax.title = wordsIn(l, i, p, q);
            p = skipSpaces(l, q);
        } else {
            int stop = int(l.indexOf(QLatin1Char('['), p));
            if (stop < 0 || stop > e) stop = e;
            int arrowEnd = 0;
            const int ar = arrowAt(l, p, &arrowEnd);
            if (ar >= 0 && ar < stop) {
                // the number just before --> starts the range
                int k = ar;
                while (k > p && l[k - 1].isSpace()) --k;
                while (k > p && !l[k - 1].isSpace()) --k;
                stop = k;
            }
            ax.title = wordsIn(l, i, p, stop);
            p = skipSpaces(l, stop);
        }
        if (p >= e) return;
        if (l[p] == QLatin1Char('[')) {
            if (!categories) {
                problem(r, i, p, e - p, tr("The y-axis takes a range, not names: y-axis \"Minutes\" 0 --> 60"));
                return;
            }
            const int close = closingAt(l, p, QLatin1Char(']'));
            if (close < 0) {
                problem(r, i, p, e - p, tr("The names start with [ but never end. Add a ] after them: x-axis [jan, feb, mar]"));
                return;
            }
            for (const Piece &pc : splitList(l, p + 1, close)) {
                Words w;
                w.text = cleanLabel(pc.text);
                w.index = i;
                w.from = pc.from;
                w.to = pc.to;
                ax.cats << w;
                if (ax.cats.size() >= 400) break;
            }
            if (close + 1 < e) note(r, i, close + 1, e - close - 1, tr("Skipped: nothing goes after the ] of the names."));
            return;
        }
        int arrowEnd = 0;
        const int ar = arrowAt(l, p, &arrowEnd);
        if (ar < 0 || ar > e) {
            problem(r, i, p, e - p, tr("“%1” isn't a range. Write the lowest and highest values with --> between: %2 0 --> 100").arg(l.mid(p, e - p), word));
            return;
        }
        const QString loText = l.mid(p, ar - p).trimmed();
        const int hp = skipSpaces(l, arrowEnd);
        const QString hiText = hp < e ? l.mid(hp, e - hp) : QString();
        if (!number(loText, &ax.lo)) {
            problem(r, i, p, std::max(1, ar - p), tr("“%1” isn't a number. A range is two numbers: %2 0 --> 100").arg(loText, word));
            return;
        }
        if (hiText.isEmpty()) {
            problem(r, i, ar, arrowEnd - ar, tr("The range needs its highest value after -->: %1 %2 --> 100").arg(word, loText));
            return;
        }
        if (!number(hiText, &ax.hi)) {
            problem(r, i, hp, e - hp, tr("“%1” isn't a number. A range is two numbers: %2 0 --> 100").arg(hiText, word));
            return;
        }
        if (ax.hi < ax.lo) std::swap(ax.lo, ax.hi);
        if (ax.hi == ax.lo) ax.hi = ax.lo + 1;
        ax.range = true;
    };

    bool capped = false;
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title"))) {
            title = titleAt(s, i, a);
            continue;
        }
        if (keywordAt(l, a, QLatin1String("x-axis"))) {
            readAxis(i, a + 6, true, xa);
            continue;
        }
        if (keywordAt(l, a, QLatin1String("y-axis"))) {
            readAxis(i, a + 6, false, ya);
            continue;
        }
        const bool isBar = keywordAt(l, a, QLatin1String("bar")), isLine = keywordAt(l, a, QLatin1String("line"));
        if (!isBar && !isLine) {
            note(r, i, a, e - a, tr("Skipped: an XY chart has title, x-axis, y-axis, bar and line lines."));
            continue;
        }
        // bar ["name"] [12, 18, 9]
        const int p = skipSpaces(l, a + (isBar ? 3 : 4));
        const int open = outsideQuotes(l, QLatin1Char('['), p, e);
        if (open < 0) {
            problem(r, i, p, std::max(1, e - p), tr("A series needs its numbers in brackets: %1 [12, 18, 9]").arg(isBar ? "bar" : "line"));
            continue;
        }
        Series se;
        se.bar = isBar;
        se.index = i;
        se.name = wordsIn(l, i, p, open);
        const int close = closingAt(l, open, QLatin1Char(']'));
        if (close < 0 || close > e) {
            problem(r, i, open, e - open, tr("The numbers start with [ but never end. Add a ] after them: %1 [12, 18, 9]").arg(isBar ? "bar" : "line"));
            continue;
        }
        if (l.mid(open + 1, close - open - 1).trimmed().isEmpty()) {
            problem(r, i, open, close - open + 1, tr("The list is empty. Put numbers in it: %1 [12, 18, 9]").arg(isBar ? "bar" : "line"));
            continue;
        }
        bool bad = false;
        for (const Piece &pc : splitList(l, open + 1, close)) {
            if (pc.text.isEmpty()) {
                problem(r, i, pc.from, 1, tr("A number is missing between two commas. Write one there or take out a comma."));
                bad = true;
                break;
            }
            // a number, maybe with its own words: 12 "label"
            QString numText = pc.text, label;
            const int qa = int(pc.text.indexOf(QLatin1Char('"')));
            if (qa > 0) {
                numText = pc.text.left(qa).trimmed();
                label = cleanLabel(pc.text.mid(qa));
            }
            double v = 0;
            if (!number(numText, &v)) {
                problem(r, i, pc.from, pc.to - pc.from, tr("“%1” isn't a number. A series holds numbers: %2 [12, 18.5, -3]").arg(pc.text, isBar ? "bar" : "line"));
                bad = true;
                break;
            }
            se.values << v;
            se.labels << label;
            if (se.values.size() >= 400) break;
        }
        if (bad) continue;
        if (close + 1 < e) note(r, i, close + 1, e - close - 1, tr("Skipped: nothing goes after the ] of the numbers."));
        if (series.size() >= 24) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first 24 series are drawn."));
            capped = true;
            continue;
        }
        series << se;
    }

    // Slots along the category axis
    int nb = 0, nl = 0;
    for (const Series &se : series) (se.bar ? nb : nl)++;
    const bool named = xa.given && !xa.range && !xa.cats.isEmpty();
    int n = 0;
    if (named) n = int(xa.cats.size());
    else
        for (const Series &se : series) n = std::max(n, int(se.values.size()));
    if (named)
        for (const Series &se : series) {
            const int m = int(se.values.size());
            const int at = skipSpaces(s.code[se.index], 0);
            const int len = endOf(s.code[se.index]) - at;
            if (m > n)
                note(r, se.index, at, len,
                     m - n == 1 ? tr("Skipped: %1 numbers for %2 names on the x-axis, so the last one isn't drawn.").arg(m).arg(n)
                                : tr("Skipped: %1 numbers for %2 names on the x-axis, so the last %3 aren't drawn.").arg(m).arg(n).arg(m - n));
            else if (m < n)
                note(r, se.index, at, len,
                     n - m == 1 ? tr("%1 numbers for %2 names on the x-axis: the last name has none.").arg(m).arg(n)
                                : tr("%1 numbers for %2 names on the x-axis: the last %3 names have none.").arg(m).arg(n).arg(n - m));
        }
    // The values' range: as written, or round numbers around the data (from 0 when it's all one side)
    double lo = 0, hi = 0;
    {
        double dmin = std::numeric_limits<double>::max(), dmax = std::numeric_limits<double>::lowest();
        for (const Series &se : series)
            for (int k = 0; k < se.values.size() && k < std::max(n, 1); ++k) {
                dmin = std::min(dmin, se.values[k]);
                dmax = std::max(dmax, se.values[k]);
            }
        if (ya.range) {
            lo = ya.lo;
            hi = ya.hi;
        } else if (dmin > dmax) {
            lo = 0;
            hi = 100;
        } else {
            lo = std::min(0.0, dmin);
            hi = std::max(0.0, dmax);
            if (hi - lo < 1e-12) hi = lo + 1;
            const double step = niceStep(hi - lo, 5);
            lo = std::floor(lo / step + 1e-9) * step;
            hi = std::ceil(hi / step - 1e-9) * step;
            if (hi <= lo) hi = lo + step;
        }
    }
    const qreal slotMin = horizontal ? std::max<qreal>(34, nb * 22 + 14) : std::max<qreal>(54, nb * 26 + 24);
    const qreal catLen = std::clamp(slotMin * std::max(n, 1), horizontal ? 240.0 : 460.0, horizontal ? 900.0 : 1200.0);
    const qreal valLen = horizontal ? 520 : 320;
    const qreal slot = catLen / std::max(n, 1);
    auto vpos = [&](double v) { return qreal((std::clamp(v, lo, hi) - lo) / (hi - lo) * valLen); };
    // A point of the plot from its place along the categories (c) and the values (v)
    auto P = [&](qreal c, qreal v) { return horizontal ? QPointF(v, c) : QPointF(c, valLen - v); };
    const qreal zero = vpos(0);

    // Gridlines and the value axis's ticks
    const double step = niceStep(hi - lo, 5);
    const int dec = decimalsFor(step);
    qreal tickWords = 0, tickHeight = 0;
    QList<Item> tickItems;
    int t = 0;
    for (double v = std::ceil(lo / step - 1e-9) * step; v <= hi + step * 1e-6 && t < 60; v += step, ++t) {
        const qreal q = vpos(v);
        if (q > 0.5) r.items << faintLine(QStringLiteral("y:%1/grid").arg(t), P(0, q), P(catLen, q));
        const QString w = num(v, dec);
        Item mark = horizontal ? line(QStringLiteral("y:%1/mark").arg(t), QPointF(q, catLen), QPointF(q, catLen + 6))
                               : line(QStringLiteral("y:%1/mark").arg(t), QPointF(-6, valLen - q), QPointF(0, valLen - q));
        mark.e.width = 1.5;
        tickItems << mark;
        Item tw = horizontal ? wordsAt(QStringLiteral("y:%1").arg(t), w, QPointF(q, catLen + 10), Qt::AlignHCenter | Qt::AlignTop, o, kSmall)
                             : wordsAt(QStringLiteral("y:%1").arg(t), w, QPointF(-10, valLen - q), Qt::AlignRight | Qt::AlignVCenter, o, kSmall);
        tickWords = std::max(tickWords, tw.e.box.width());
        tickHeight = std::max(tickHeight, tw.e.box.height());
        tickItems << tw;
    }
    if (lo < 0 && hi > 0) {
        Item z = line(QStringLiteral("zero"), P(0, zero), P(catLen, zero));
        z.e.width = 1.5;
        z.e.opacity = 0.7;
        r.items << z;
    }
    // Bars, side by side in each slot
    QSet<QString> used;
    int b = 0;
    for (const Series &se : series) {
        if (!se.bar) continue;
        const qreal group = slot * (nb > 1 ? 0.8 : 0.62);
        const qreal bw = group / nb;
        for (int k = 0; k < se.values.size() && k < std::max(n, 1); ++k) {
            const qreal c0 = (k + 0.5) * slot - group / 2 + b * bw + (nb > 1 ? 1.5 : 0);
            const qreal c1 = c0 + bw - (nb > 1 ? 3 : 0);
            Item bar = filledRect(QStringLiteral("bar:%1/%2").arg(b).arg(k), QRectF(P(c0, zero), P(c1, vpos(se.values[k]))), softFill(b));
            bar.e.width = 1.5;
            tieLine(bar, se.index);
            r.items << bar;
            if (!se.labels.value(k).isEmpty()) {
                const qreal v = vpos(se.values[k]);
                const bool up = se.values[k] >= 0;
                Item w = horizontal ? wordsAt(bar.key + QStringLiteral("/label"), se.labels[k], QPointF(v + (up ? 6 : -6), (c0 + c1) / 2),
                                              (up ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter, o, kSmall)
                                    : wordsAt(bar.key + QStringLiteral("/label"), se.labels[k], QPointF((c0 + c1) / 2, valLen - v + (up ? -4 : 4)),
                                              Qt::AlignHCenter | (up ? Qt::AlignBottom : Qt::AlignTop), o, kSmall);
                tieLine(w, se.index);
                r.items << w;
            }
        }
        ++b;
    }
    // The axes
    Item valueAxis = horizontal ? line(QStringLiteral("axis:y"), QPointF(0, catLen), QPointF(valLen, catLen))
                                : line(QStringLiteral("axis:y"), QPointF(0, 0), QPointF(0, valLen));
    Item catAxis = horizontal ? line(QStringLiteral("axis:x"), QPointF(0, 0), QPointF(0, catLen))
                              : line(QStringLiteral("axis:x"), QPointF(0, valLen), QPointF(catLen, valLen));
    r.items << valueAxis << catAxis << tickItems;
    // The categories' words (or a numeric x-axis's ticks)
    qreal catWords = 0, catHeight = 0;
    if (xa.given && xa.range) {
        const double xs = niceStep(xa.hi - xa.lo, std::clamp(int(catLen / 90), 2, 10));
        const int xd = decimalsFor(xs);
        int k = 0;
        for (double v = std::ceil(xa.lo / xs - 1e-9) * xs; v <= xa.hi + xs * 1e-6 && k < 60; v += xs, ++k) {
            const qreal c = slot / 2 + (v - xa.lo) / (xa.hi - xa.lo) * (catLen - slot);
            Item mark = horizontal ? line(QStringLiteral("x:%1/mark").arg(k), QPointF(-6, c), QPointF(0, c))
                                   : line(QStringLiteral("x:%1/mark").arg(k), QPointF(c, valLen), QPointF(c, valLen + 6));
            mark.e.width = 1.5;
            r.items << mark;
            Item w = horizontal ? wordsAt(QStringLiteral("x:%1").arg(k), num(v, xd), QPointF(-10, c), Qt::AlignRight | Qt::AlignVCenter, o, kSmall)
                                : wordsAt(QStringLiteral("x:%1").arg(k), num(v, xd), QPointF(c, valLen + 10), Qt::AlignHCenter | Qt::AlignTop, o, kSmall);
            catWords = std::max(catWords, w.e.box.width());
            catHeight = std::max(catHeight, w.e.box.height());
            r.items << w;
        }
    } else {
        for (int k = 0; k < n; ++k) {
            const QString name = named ? xa.cats[k].text : QString::number(k + 1);
            const qreal c = (k + 0.5) * slot;
            const QString text = horizontal ? wrapWords(name, kSmall, o, 160) : wrapWords(name, kSmall, o, std::max<qreal>(40, slot - 6));
            Item w = horizontal ? wordsAt(QStringLiteral("x:%1").arg(k), text, QPointF(-10, c), Qt::AlignRight | Qt::AlignVCenter, o, kSmall)
                                : wordsAt(QStringLiteral("x:%1").arg(k), text, QPointF(c, valLen + 10), Qt::AlignHCenter | Qt::AlignTop, o, kSmall);
            if (named) tie(w, xa.cats[k]);
            catWords = std::max(catWords, w.e.box.width());
            catHeight = std::max(catHeight, w.e.box.height());
            r.items << w;
        }
    }
    // Lines, with a dot on each value
    int j = 0;
    for (const Series &se : series) {
        if (se.bar) continue;
        const QColor colour = nb > 0 ? cycle({QColor("#F59E0B"), QColor("#DC2626"), QColor("#9333EA"), QColor("#16A34A"), QColor("#2563EB"), QColor("#475569")}, j)
                                     : strongInk(j == 1 ? 2 : j == 2 ? 1 : j);
        const QString key = QStringLiteral("line:%1").arg(j);
        QList<QPointF> pts;
        for (int k = 0; k < se.values.size() && k < std::max(n, 1); ++k) pts << P((k + 0.5) * slot, vpos(se.values[k]));
        if (pts.size() >= 2) {
            // A pen stroke is smoothed through the middles of its points: points just
            // either side of each value keep it straight between values and through them
            QList<QPointF> through{pts.first()};
            for (int k = 1; k < pts.size(); ++k) {
                const QPointF d = pts[k] - pts[k - 1];
                const qreal len = std::hypot(d.x(), d.y());
                if (len > 1e-6) {
                    const QPointF step = d / len * std::min<qreal>(3, len / 3);
                    through << pts[k - 1] + step << pts[k] - step;
                }
                through << pts[k];
            }
            Item pen;
            pen.key = key;
            pen.e.type = Type::Pen;
            pen.e.points = through;
            pen.e.stroke = colour;
            pen.e.width = 3;
            pen.e.box = QPolygonF(pts).boundingRect();
            tieLine(pen, se.index);
            r.items << pen;
        }
        for (int k = 0; k < pts.size(); ++k) {
            Item dot = box(Type::Ellipse, key + QStringLiteral("/%1").arg(k), QRectF(pts[k] - QPointF(5, 5), QSizeF(10, 10)));
            dot.e.fillKind = Fill::Solid;
            dot.e.fill = colour;
            dot.e.stroke = colour;
            dot.e.width = 1.5;
            tieLine(dot, se.index);
            r.items << dot;
            if (!se.labels.value(k).isEmpty()) {
                Item w = wordsAt(dot.key + QStringLiteral("/label"), se.labels[k], pts[k] + QPointF(0, -8), Qt::AlignHCenter | Qt::AlignBottom, o, kSmall);
                tieLine(w, se.index);
                r.items << w;
            }
        }
        ++j;
    }
    // Axis titles
    if (!xa.title.text.isEmpty()) {
        Item w = horizontal ? turnedWords(QStringLiteral("x:title"), xa.title.text, QPointF(-10 - catWords - 14 - textSize(xa.title.text, kLabel, o).height() / 2, catLen / 2), o, kLabel)
                            : wordsAt(QStringLiteral("x:title"), xa.title.text, QPointF(catLen / 2, valLen + 10 + catHeight + 10), Qt::AlignHCenter | Qt::AlignTop, o, kLabel);
        tie(w, xa.title);
        r.items << w;
    }
    if (!ya.title.text.isEmpty()) {
        Item w = horizontal ? wordsAt(QStringLiteral("y:title"), ya.title.text, QPointF(valLen / 2, catLen + 10 + tickHeight + 10), Qt::AlignHCenter | Qt::AlignTop, o, kLabel)
                            : turnedWords(QStringLiteral("y:title"), ya.title.text, QPointF(-10 - tickWords - 14 - textSize(ya.title.text, kLabel, o).height() / 2, valLen / 2), o, kLabel);
        tie(w, ya.title);
        r.items << w;
    }
    // A key when the series have names
    bool anyName = false;
    for (const Series &se : series) anyName = anyName || !se.name.text.isEmpty();
    if (anyName) {
        const QRectF ext = extent(r.items);
        qreal x = 0;
        const qreal y = ext.bottom() + 20;
        int bi = 0, li = 0;
        for (const Series &se : series) {
            const int idx = se.bar ? bi++ : li++;
            if (se.name.text.isEmpty()) continue;
            const QString key = (se.bar ? QStringLiteral("bar:%1") : QStringLiteral("line:%1")).arg(idx);
            if (se.bar) {
                Item sq = filledRect(key + QStringLiteral("/key"), QRectF(x, y, 20, 20), softFill(idx));
                sq.e.width = 1.5;
                tieLine(sq, se.index);
                r.items << sq;
            } else {
                const QColor colour = nb > 0 ? cycle({QColor("#F59E0B"), QColor("#DC2626"), QColor("#9333EA"), QColor("#16A34A"), QColor("#2563EB"), QColor("#475569")}, idx)
                                             : strongInk(idx == 1 ? 2 : idx == 2 ? 1 : idx);
                Item ln = line(key + QStringLiteral("/key"), QPointF(x, y + 10), QPointF(x + 22, y + 10));
                ln.e.stroke = colour;
                ln.e.width = 3;
                tieLine(ln, se.index);
                r.items << ln;
            }
            Item w = wordsAt(key + QStringLiteral("/name"), se.name.text, QPointF(x + 30, y + 10), Qt::AlignLeft | Qt::AlignVCenter, o, kLabel);
            tie(w, se.name);
            r.items << w;
            x = w.e.box.right() + 28;
        }
    }
    if (series.isEmpty() && r.ok()) note(r, s.header, 0, 0, tr("Nothing to draw yet: add a series on its own line, like bar [12, 18, 9]"));
    finish(r, s, title, o);
    QStringList parts;
    if (nb) parts << count(nb, "bar series", "bar series");
    if (nl) parts << count(nl, "line", "lines");
    parts << count(n, "value", "values") + (series.size() > 1 ? tr(" each") : QString());
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateXY()
{
    return QStringLiteral(
        "xychart-beta\n"
        "    title \"Building a Zirah image\"\n"
        "    x-axis \"Release\" [\"0.1\", \"0.2\", \"0.3\", \"0.4\", \"0.5\", \"0.6\"]\n"
        "    y-axis \"Minutes\" 0 --> 60\n"
        "    bar \"Whole build\" [52, 47, 41, 38, 33, 29]\n"
        "    line \"Tests in QEMU\" [12, 14, 15, 15, 17, 18]\n");
}

// ==== Sankey ===================================================================================

namespace
{
struct CsvField {
    QString text;
    int from = 0, to = 0;
};

// One CSV row: fields split by commas, "quoted, with commas", "" for a quote inside.
// 0: fine; 1: a quote at *bad never ends; 2: words after a closing quote at *bad
int csvRow(const QString &l, int from, int to, QList<CsvField> &out, int *bad)
{
    int k = from;
    while (true) {
        while (k < to && l[k].isSpace()) ++k;
        CsvField f;
        f.from = k;
        if (k < to && l[k] == QLatin1Char('"')) {
            int j = k + 1;
            bool closed = false;
            while (j < to) {
                if (l[j] == QLatin1Char('"')) {
                    if (j + 1 < to && l[j + 1] == QLatin1Char('"')) {
                        f.text += QLatin1Char('"');
                        j += 2;
                        continue;
                    }
                    closed = true;
                    ++j;
                    break;
                }
                f.text += l[j++];
            }
            if (!closed) {
                *bad = k;
                return 1;
            }
            f.to = j;
            k = j;
            while (k < to && l[k].isSpace()) ++k;
            if (k < to && l[k] != QLatin1Char(',')) {
                *bad = k;
                return 2;
            }
        } else {
            int j = k;
            while (j < to && l[j] != QLatin1Char(',')) ++j;
            int e = j;
            while (e > k && l[e - 1].isSpace()) --e;
            f.text = l.mid(k, e - k);
            f.to = e;
            k = j;
        }
        out << f;
        if (out.size() > 16) return 0;
        if (k < to && l[k] == QLatin1Char(',')) {
            ++k;
            continue;
        }
        return 0;
    }
}
}

Result readSankey(const Source &s, const Options &o)
{
    Result r;
    plainHeader(r, s, QStringLiteral("sankey"));
    Words title;
    struct Flow {
        int a = 0, b = 0;
        double v = 0;
        int index = 0;
        bool kept = true;
        qreal y0 = 0, y1 = 0;
    };
    QList<Flow> flows;
    QStringList names;
    QHash<QString, int> idOf;
    QList<QList<int>> mentions;    // lines naming each node
    bool capped = false;
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title")) && !l.contains(QLatin1Char(','))) {
            title = titleAt(s, i, a);
            note(r, i, a, e - a, tr("Mermaid's sankey takes its title from front matter: --- title: %1 --- above sankey-beta").arg(title.text));
            continue;
        }
        QList<CsvField> f;
        int bad = -1;
        const int rc = csvRow(l, a, e, f, &bad);
        if (rc == 1) {
            problem(r, i, bad, e - bad, tr("The name starts with \" but never ends. Add a \" after it: \"USB stick, 16 GB\",Installed,40"));
            continue;
        }
        if (rc == 2) {
            problem(r, i, bad, e - bad, tr("Put a comma right after the closing quote: \"USB stick\",Installed,40"));
            continue;
        }
        if (f.size() != 3) {
            problem(r, i, a, e - a,
                    f.size() < 3 ? tr("A flow is three things split by commas, source,target,value: Downloads,USB stick,40")
                                 : tr("A flow is three things, source,target,value, but this has %1. Put names with commas in quotes: \"Files, docs\",USB stick,40").arg(f.size()));
            continue;
        }
        if (f[0].text.trimmed().isEmpty() || f[1].text.trimmed().isEmpty()) {
            const CsvField &at = f[0].text.trimmed().isEmpty() ? f[0] : f[1];
            problem(r, i, at.from, 1, tr("A flow needs a source and a target before its value: Downloads,USB stick,40"));
            continue;
        }
        double v = 0;
        if (!number(f[2].text, &v)) {
            problem(r, i, f[2].from, std::max(1, f[2].to - f[2].from),
                    f[2].text.isEmpty() ? tr("The flow needs a value after the last comma: %1,%2,40").arg(f[0].text, f[1].text)
                                        : tr("“%1” isn't a number. The last part of a flow is how much: %2,%3,40").arg(f[2].text, f[0].text, f[1].text));
            continue;
        }
        if (v < 0) {
            problem(r, i, f[2].from, f[2].to - f[2].from, tr("A flow can't be negative. Use 0 or more: %1,%2,%3").arg(f[0].text, f[1].text, num(-v)));
            continue;
        }
        if (flows.size() >= 2000) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first 2000 flows are drawn."));
            capped = true;
            continue;
        }
        int ends[2];
        bool full = false;
        for (int k = 0; k < 2; ++k) {
            const QString n = f[k].text.trimmed();
            if (!idOf.contains(n)) {
                if (names.size() >= 400) {
                    full = true;
                    break;
                }
                idOf.insert(n, int(names.size()));
                names << n;
                mentions << QList<int>();
            }
            ends[k] = idOf.value(n);
            if (!mentions[ends[k]].contains(i + 1)) mentions[ends[k]] << i + 1;
        }
        if (full) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first 400 names are drawn."));
            capped = true;
            continue;
        }
        Flow fl;
        fl.a = ends[0];
        fl.b = ends[1];
        fl.v = v;
        fl.index = i;
        flows << fl;
    }
    const int N = int(names.size());

    // Flows only go forward: a flow back into what it came from (a loop) is left out
    QList<QList<int>> outs(N), ins(N);
    for (int k = 0; k < flows.size(); ++k) outs[flows[k].a] << k;
    {
        QList<int> state(N, 0);
        std::function<void(int)> visit = [&](int u) {
            state[u] = 1;
            for (int fi : std::as_const(outs[u])) {
                Flow &fl = flows[fi];
                if (state[fl.b] == 1) {
                    fl.kept = false;
                    const QString &l = s.code[fl.index];
                    const int a = skipSpaces(l, 0);
                    note(r, fl.index, a, endOf(l) - a,
                         fl.a == fl.b ? tr("Skipped: “%1” flows into itself; a sankey's flows only go forward.").arg(names[fl.a])
                                      : tr("Skipped: %1 → %2 makes a loop; a sankey's flows only go forward.").arg(names[fl.a], names[fl.b]));
                } else if (state[fl.b] == 0) visit(fl.b);
            }
            state[u] = 2;
        };
        for (int u = 0; u < N; ++u)
            if (state[u] == 0) visit(u);
    }
    for (QList<int> &list : outs) list.clear();
    QList<double> inSum(N, 0), outSum(N, 0);
    for (int k = 0; k < flows.size(); ++k) {
        if (!flows[k].kept) continue;
        outs[flows[k].a] << k;
        ins[flows[k].b] << k;
        outSum[flows[k].a] += flows[k].v;
        inSum[flows[k].b] += flows[k].v;
    }
    // Columns: the longest way from a source; ends move to the last column (as Mermaid's "justify")
    QList<int> col(N, 0);
    {
        QList<int> indeg(N, 0), queue;
        for (int u = 0; u < N; ++u) indeg[u] = int(ins[u].size());
        for (int u = 0; u < N; ++u)
            if (!indeg[u]) queue << u;
        for (int qi = 0; qi < queue.size(); ++qi) {
            const int u = queue[qi];
            for (int fi : std::as_const(outs[u])) {
                const int v = flows[fi].b;
                col[v] = std::max(col[v], col[u] + 1);
                if (--indeg[v] == 0) queue << v;
            }
        }
    }
    int last = 0;
    for (int u = 0; u < N; ++u) last = std::max(last, col[u]);
    for (int u = 0; u < N; ++u)
        if (outs[u].isEmpty() && !ins[u].isEmpty()) col[u] = last;
    QList<QList<int>> columns(last + 1);
    for (int u = 0; u < N; ++u) columns[col[u]] << u;

    // Sizes: each node as tall as what flows through it
    QList<double> value(N, 0);
    for (int u = 0; u < N; ++u) value[u] = std::max(inSum[u], outSum[u]);
    const qreal gap = 26, nodeW = 16;
    int most = 1;
    for (const QList<int> &c : columns) most = std::max(most, int(c.size()));
    const qreal Ht = std::max<qreal>(360, most * (gap + 18));
    double k = std::numeric_limits<double>::max();
    for (const QList<int> &c : columns) {
        double sum = 0;
        for (int u : c) sum += value[u];
        if (sum > 0) k = std::min(k, (Ht - gap * (c.size() - 1)) / sum);
    }
    if (!(k < std::numeric_limits<double>::max()) || k <= 0) k = 1;
    QList<qreal> h(N), y(N, 0);
    for (int u = 0; u < N; ++u) h[u] = std::max<qreal>(3, value[u] * k);
    QList<qreal> colH(columns.size(), 0);
    qreal tallest = 0;
    auto stack = [&]() {
        for (int c = 0; c < columns.size(); ++c) {
            qreal total = 0;
            for (int u : columns[c]) total += h[u];
            colH[c] = total + gap * std::max<qsizetype>(0, columns[c].size() - 1);
            tallest = std::max(tallest, colH[c]);
        }
        for (int c = 0; c < columns.size(); ++c) {
            qreal at = (tallest - colH[c]) / 2;
            for (int u : columns[c]) {
                y[u] = at;
                at += h[u] + gap;
            }
        }
    };
    stack();
    // Order each column by where its flows come from, then by where they go (fewer crossings)
    auto centre = [&](int u) { return y[u] + h[u] / 2; };
    for (int pass = 0; pass < 6; ++pass) {
        for (int forward = 1; forward >= 0; --forward) {
            for (int ci = 0; ci < columns.size(); ++ci) {
                const int c = forward ? ci : int(columns.size()) - 1 - ci;
                QHash<int, qreal> want;
                for (int u : columns[c]) {
                    double sum = 0, weight = 0;
                    for (int fi : forward ? ins[u] : outs[u]) {
                        const int other = forward ? flows[fi].a : flows[fi].b;
                        sum += centre(other) * flows[fi].v;
                        weight += flows[fi].v;
                    }
                    want.insert(u, weight > 0 ? sum / weight : centre(u));
                }
                std::stable_sort(columns[c].begin(), columns[c].end(), [&](int p, int q) { return want.value(p) < want.value(q); });
            }
            stack();
        }
    }
    // Where each flow leaves and arrives: stacked in order of the other end
    for (int u = 0; u < N; ++u) {
        QList<int> o2 = outs[u], i2 = ins[u];
        std::stable_sort(o2.begin(), o2.end(), [&](int p, int q) { return centre(flows[p].b) < centre(flows[q].b); });
        std::stable_sort(i2.begin(), i2.end(), [&](int p, int q) { return centre(flows[p].a) < centre(flows[q].a); });
        qreal at = y[u] + (h[u] - outSum[u] * k) / 2;
        for (int fi : o2) {
            flows[fi].y0 = at;
            at += flows[fi].v * k;
        }
        at = y[u] + (h[u] - inSum[u] * k) / 2;
        for (int fi : i2) {
            flows[fi].y1 = at;
            at += flows[fi].v * k;
        }
    }
    // Columns far enough apart for the names between them
    qreal widest = 0;
    for (int u = 0; u < N; ++u) widest = std::max(widest, textSize(names[u], kSmall, o).width() + textSize(grouped(value[u]), kTiny, o).width());
    const qreal colGap = std::clamp<qreal>(widest + 110, 220, 460);
    auto xOf = [&](int u) { return col[u] * colGap; };

    // Ribbons under everything, coloured by where they come from
    QHash<QString, int> pairCount;
    for (const Flow &fl : std::as_const(flows)) {
        if (!fl.kept) continue;
        const QString base = QStringLiteral("e:%1>%2").arg(names[fl.a], names[fl.b]);
        const int nth = pairCount.value(base, 0);
        pairCount.insert(base, nth + 1);
        const qreal w = std::max<qreal>(1.2, fl.v * k);
        if (fl.v * k < 0.2) continue;
        const qreal x0 = xOf(fl.a) + nodeW, x1 = xOf(fl.b);
        const qreal mx = (x0 + x1) / 2;
        auto bez = [&](qreal t, qreal ya, qreal yb) {
            const qreal u = 1 - t;
            const qreal x = u * u * u * x0 + 3 * u * u * t * mx + 3 * u * t * t * mx + t * t * t * x1;
            const qreal yy = u * u * u * ya + 3 * u * u * t * ya + 3 * u * t * t * yb + t * t * t * yb;
            return QPointF(x, yy);
        };
        // A band of rounded corners (so the sketchy fill follows the curve without jags), with
        // points right next to its four ends so those stay square against the nodes
        const int steps = std::clamp(int(std::hypot(x1 - x0, fl.y1 - fl.y0) / 30), 4, 14);
        auto edge = [&](qreal ya, qreal yb, bool back) {
            QList<QPointF> e;
            e << bez(0, ya, yb) << bez(0, ya, yb) + QPointF(0.6, 0);
            for (int j = 1; j < steps; ++j) e << bez(qreal(j) / steps, ya, yb);
            e << bez(1, ya, yb) - QPointF(0.6, 0) << bez(1, ya, yb);
            if (back) std::reverse(e.begin(), e.end());
            return e;
        };
        const QList<QPointF> pts = edge(fl.y0, fl.y1, false) + edge(fl.y0 + w, fl.y1 + w, true);
        Item band = polygon(base + QStringLiteral("#%1").arg(nth), pts);
        fillOnly(band, midFill(fl.a), 0.38);
        band.e.round = true;
        tieLine(band, fl.index);
        r.items << band;
    }
    // Nodes and their names
    for (int u = 0; u < N; ++u) {
        const QString key = QStringLiteral("n:") + names[u];
        Item node = filledRect(key, QRectF(xOf(u), y[u], nodeW, h[u]), softFill(u));
        node.e.width = 1.5;
        node.lines = mentions[u];
        node.line = mentions[u].value(0, -1);
        r.items << node;
        const qreal cy = y[u] + h[u] / 2;
        const bool left = col[u] == 0 && last > 0;
        const QString amount = grouped(value[u]);
        if (left) {
            Item v = wordsAt(key + QStringLiteral("/value"), amount, QPointF(xOf(u) - 8, cy), Qt::AlignRight | Qt::AlignVCenter, o, kTiny);
            v.e.stroke = kMuted;
            Item t = wordsAt(key + QStringLiteral("/label"), names[u], QPointF(v.e.box.left() - 6, cy), Qt::AlignRight | Qt::AlignVCenter, o, kSmall);
            t.lines = mentions[u];
            r.items << t << v;
        } else {
            Item t = wordsAt(key + QStringLiteral("/label"), names[u], QPointF(xOf(u) + nodeW + 8, cy), Qt::AlignLeft | Qt::AlignVCenter, o, kSmall);
            t.lines = mentions[u];
            Item v = wordsAt(key + QStringLiteral("/value"), amount, QPointF(t.e.box.right() + 6, cy), Qt::AlignLeft | Qt::AlignVCenter, o, kTiny);
            v.e.stroke = kMuted;
            r.items << t << v;
        }
    }
    if (flows.isEmpty() && r.ok()) note(r, s.header, 0, 0, tr("Nothing to draw yet: add flows below, one per line, like Downloads,USB stick,40"));
    finish(r, s, title, o);
    int kept = 0;
    for (const Flow &fl : std::as_const(flows)) kept += fl.kept;
    r.summary = count(N, "node", "nodes") + QStringLiteral(" · ") + count(kept, "flow", "flows");
    return r;
}

QString templateSankey()
{
    return QStringLiteral(
        "sankey-beta\n"
        "\n"
        "Zirah downloads,USB stick,640\n"
        "Zirah downloads,Virtual machine,210\n"
        "Zirah downloads,Not used,90\n"
        "USB stick,Installed,520\n"
        "USB stick,Live session only,120\n"
        "Virtual machine,Installed,80\n"
        "Virtual machine,Live session only,130\n"
        "Installed,Used every day,470\n"
        "Installed,Removed,130\n");
}

// ==== Radar ====================================================================================

namespace
{
// Several lines read as one (a curve's values may run over lines), keeping where each character was
struct Joined {
    QString t;
    QList<int> line, col;
    void add(const QString &l, int index)
    {
        for (int c = 0; c < l.size(); ++c) {
            t += l[c];
            line << index;
            col << c;
        }
        t += QLatin1Char(' ');
        line << index;
        col << int(l.size());
    }
    int lineAt(int k) const { return line.isEmpty() ? 0 : line[std::clamp(k, 0, int(line.size()) - 1)]; }
    int colAt(int k) const { return col.isEmpty() ? 0 : col[std::clamp(k, 0, int(col.size()) - 1)]; }
    // A Words for [from, to) when it sits on one line
    Words words(int from, int to) const
    {
        Words w;
        if (to <= from || lineAt(from) != lineAt(to - 1)) return w;
        w.text = cleanLabel(t.mid(from, to - from));
        w.index = lineAt(from);
        w.from = colAt(from);
        w.to = colAt(to - 1) + 1;
        return w;
    }
};

// A Mermaid id: letters, digits and _, with - inside
int idEnd(const QString &t, int k)
{
    if (k >= t.size() || !(t[k].isLetterOrNumber() || t[k] == QLatin1Char('_'))) return k;
    int e = k + 1;
    while (e < t.size() && (t[e].isLetterOrNumber() || t[e] == QLatin1Char('_') || t[e] == QLatin1Char('-'))) ++e;
    while (e > k + 1 && t[e - 1] == QLatin1Char('-')) --e;
    return e;
}
}

Result readRadar(const Source &s, const Options &o)
{
    Result r;
    plainHeader(r, s, QStringLiteral("radar"));
    Words title;
    struct Axis {
        QString id;
        Words idAt, label;
    };
    struct Entry {
        QString axis;    // empty: by order
        double value = 0;
        int k = 0;       // where in the joined text
    };
    struct Curve {
        QString id;
        Words idAt, label;
        QList<Entry> entries;
        QList<double> values;
        QList<int> lines;
    };
    QList<Axis> axes;
    QList<Curve> curves;
    QHash<QString, int> axisIndex;
    double maxV = 0, minV = 0;
    bool hasMax = false, hasMin = false, legend = true, polygonRings = false, tooManyAxes = false, tooManyCurves = false;
    int ticks = 5;

    auto fail = [&](const Joined &j, int k, int len, const QString &msg) {
        const int ln = j.lineAt(k);
        problem(r, ln, j.colAt(k), j.lineAt(k + std::max(0, len - 1)) == ln ? len : 0, msg);
    };
    // name ["Label"]: returns where it ends, -1 after a mistake
    auto readName = [&](const Joined &j, int k, QString *id, Words *idAt, Words *label, const QString &example) -> int {
        const QString &t = j.t;
        const int ie = idEnd(t, k);
        if (ie == k) {
            fail(j, k, std::max(1, endOf(t) - k), tr("This needs a name made of letters and digits first: %1").arg(example));
            return -1;
        }
        *id = t.mid(k, ie - k);
        *idAt = j.words(k, ie);
        *label = Words();
        k = skipSpaces(t, ie);
        if (k < t.size() && t[k] == QLatin1Char('[')) {
            const int q = skipSpaces(t, k + 1);
            if (q >= t.size() || !isQuote(t[q])) {
                fail(j, k, 1, tr("The label goes in quotes inside the brackets: %1[\"Label\"]").arg(*id));
                return -1;
            }
            const int qe = quoteEnd(t, q);
            if (qe < 0) {
                fail(j, q, std::max(1, endOf(t) - q), tr("The label starts with \" but never ends. Add a \" after it: %1[\"Label\"]").arg(*id));
                return -1;
            }
            *label = j.words(q, qe);
            if (label->text.isEmpty()) label->text = cleanLabel(t.mid(q, qe - q));
            k = skipSpaces(t, qe);
            if (k >= t.size() || t[k] != QLatin1Char(']')) {
                fail(j, k, 1, tr("The label starts with [ but never ends. Add a ] after it: %1[\"%2\"]").arg(*id, label->text));
                return -1;
            }
            k = skipSpaces(t, k + 1);
        }
        return k;
    };

    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title"))) {
            title = titleAt(s, i, a);
            continue;
        }
        if (keywordAt(l, a, QLatin1String("axis"))) {
            Joined j;
            j.add(l, i);
            int k = skipSpaces(j.t, a + 4);
            while (k >= 0 && k < endOf(j.t)) {
                Axis ax;
                k = readName(j, k, &ax.id, &ax.idAt, &ax.label, QStringLiteral("axis speed, looks[\"Looks\"]"));
                if (k < 0) break;
                if (axisIndex.contains(ax.id)) note(r, i, ax.idAt.from, int(ax.id.size()), tr("Skipped: there's already an axis %1.").arg(ax.id));
                else if (axes.size() >= 48) {
                    if (!tooManyAxes) note(r, i, ax.idAt.from, int(ax.id.size()), tr("Skipped: only the first 48 axes are drawn."));
                    tooManyAxes = true;
                } else {
                    axisIndex.insert(ax.id, int(axes.size()));
                    axes << ax;
                }
                if (k < j.t.size() && j.t[k] == QLatin1Char(',')) {
                    k = skipSpaces(j.t, k + 1);
                    continue;
                }
                if (k < endOf(j.t)) fail(j, k, 1, tr("Put a comma between axes: axis speed, looks, price"));
                break;
            }
            continue;
        }
        if (keywordAt(l, a, QLatin1String("curve"))) {
            // The values may run over several lines, up to the closing }
            Joined j;
            j.add(l, i);
            while (j.t.count(QLatin1Char('{')) > j.t.count(QLatin1Char('}')) && i + 1 < s.count() && j.t.size() < 20000) {
                ++i;
                j.add(s.code[i], i);
            }
            const QString &t = j.t;
            int k = skipSpaces(t, a + 5);
            while (k >= 0 && k < endOf(t)) {
                Curve cu;
                k = readName(j, k, &cu.id, &cu.idAt, &cu.label, QStringLiteral("curve a[\"Frosted\"]{1, 2, 3}"));
                if (k < 0) break;
                if (k >= t.size() || t[k] != QLatin1Char('{')) {
                    fail(j, k, 1, tr("A curve needs its values in braces: curve %1{1, 2, 3}").arg(cu.id));
                    k = -1;
                    break;
                }
                const int close = int(t.indexOf(QLatin1Char('}'), k));
                if (close < 0) {
                    fail(j, k, std::max(1, endOf(t) - k), tr("The values start with { but never end. Add a } after them: curve %1{1, 2, 3}").arg(cu.id));
                    k = -1;
                    break;
                }
                bool bad = false;
                if (t.mid(k + 1, close - k - 1).trimmed().isEmpty()) {
                    fail(j, k, close - k + 1, tr("The curve has no values. Put one per axis in the braces: curve %1{1, 2, 3}").arg(cu.id));
                    bad = true;
                }
                for (const Piece &pc : bad ? QList<Piece>() : splitList(t, k + 1, close)) {
                    Entry en;
                    en.k = pc.from;
                    QString numText = pc.text;
                    if (!pc.text.isEmpty() && (pc.text[0].isLetter() || pc.text[0] == QLatin1Char('_'))) {
                        // axis: value (the colon may be left out)
                        const int ie = idEnd(pc.text, 0);
                        en.axis = pc.text.left(ie);
                        int v = skipSpaces(pc.text, ie);
                        if (v < pc.text.size() && pc.text[v] == QLatin1Char(':')) v = skipSpaces(pc.text, v + 1);
                        numText = pc.text.mid(v);
                    }
                    if (!number(numText, &en.value)) {
                        fail(j, pc.from, std::max(1, pc.to - pc.from),
                             pc.text.isEmpty() ? tr("A value is missing between two commas. Write one there or take out a comma.")
                                               : tr("“%1” isn't a number. A curve's values are numbers, like {1, 2.5, 3} or {speed: 4, looks: 2}").arg(pc.text));
                        bad = true;
                        break;
                    }
                    if (!cu.entries.isEmpty() && cu.entries.first().axis.isEmpty() != en.axis.isEmpty()) {
                        fail(j, pc.from, pc.to - pc.from, tr("Give all the values by axis name or none of them: {1, 2, 3} or {speed: 1, looks: 2}"));
                        bad = true;
                        break;
                    }
                    if (!en.axis.isEmpty() && !axisIndex.contains(en.axis)) {
                        QStringList ids;
                        for (const Axis &ax : std::as_const(axes)) ids << ax.id;
                        fail(j, pc.from, int(en.axis.size()),
                             ids.isEmpty() ? tr("There's no axis %1. Add it first: axis %1").arg(en.axis)
                                           : tr("There's no axis %1. The axes are %2").arg(en.axis, ids.mid(0, 12).join(QStringLiteral(", "))));
                        bad = true;
                        break;
                    }
                    cu.entries << en;
                    if (cu.entries.size() >= 200) break;
                }
                for (int ln = j.lineAt(0); ln <= j.lineAt(close); ++ln) cu.lines << ln + 1;
                if (!bad) {
                    if (curves.size() < 24) curves << cu;
                    else if (!tooManyCurves) {
                        note(r, cu.idAt.index, cu.idAt.from, int(cu.id.size()), tr("Skipped: only the first 24 curves are drawn."));
                        tooManyCurves = true;
                    }
                }
                k = skipSpaces(t, close + 1);
                if (k < t.size() && t[k] == QLatin1Char(',')) {
                    k = skipSpaces(t, k + 1);
                    continue;
                }
                if (k < endOf(t)) fail(j, k, 1, tr("Put a comma between curves: curve a{1, 2, 3}, b{3, 2, 1}"));
                break;
            }
            continue;
        }
        // Options: max 10, min 0, ticks 5, showLegend false, graticule polygon (several split by commas)
        static const QStringList optionWords = {QStringLiteral("max"), QStringLiteral("min"), QStringLiteral("ticks"),
                                                QStringLiteral("showLegend"), QStringLiteral("graticule")};
        bool option = false;
        for (const QString &w : optionWords) option = option || keywordAt(l, a, QLatin1String(w.toLatin1()));
        if (!option) {
            note(r, i, a, e - a, tr("Skipped: a radar has title, axis, curve and option lines (max, min, ticks, showLegend, graticule)."));
            continue;
        }
        for (const Piece &pc : splitList(l, a, e)) {
            const QStringList parts = pc.text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            const QString name = parts.value(0), value = parts.value(1);
            double v = 0;
            const bool isNum = number(value, &v);
            if (parts.size() != 2) note(r, i, pc.from, pc.to - pc.from, tr("Skipped: an option is a name and a value, like max 10"));
            else if (name == QLatin1String("max") && isNum) {
                maxV = v;
                hasMax = true;
            } else if (name == QLatin1String("min") && isNum) {
                minV = v;
                hasMin = true;
            } else if (name == QLatin1String("ticks") && isNum && v >= 1) ticks = std::clamp(int(std::lround(v)), 1, 20);
            else if (name == QLatin1String("showLegend") && (value == QLatin1String("true") || value == QLatin1String("false")))
                legend = value == QLatin1String("true");
            else if (name == QLatin1String("graticule") && (value == QLatin1String("circle") || value == QLatin1String("polygon")))
                polygonRings = value == QLatin1String("polygon");
            else if (name == QLatin1String("showLegend") || name == QLatin1String("graticule"))
                problem(r, i, pc.from, pc.to - pc.from,
                        name == QLatin1String("showLegend") ? tr("showLegend is true or false: showLegend false")
                                                            : tr("graticule is circle or polygon: graticule polygon"));
            else if (optionWords.contains(name))
                problem(r, i, pc.from, pc.to - pc.from, tr("“%1” isn't a number. %2 takes one, like %2 %3").arg(value, name, name == QLatin1String("ticks") ? "5" : "10"));
            else note(r, i, pc.from, pc.to - pc.from, tr("Skipped: radar options are max, min, ticks, showLegend and graticule."));
        }
    }

    // Each curve's value on each axis
    const int n = int(axes.size());
    double highest = 0;
    bool any = false;
    for (Curve &cu : curves) {
        cu.values = QList<double>(n, hasMin ? minV : 0);
        bool byName = !cu.entries.isEmpty() && !cu.entries.first().axis.isEmpty();
        if (byName) {
            QList<bool> got(n, false);
            for (const Entry &en : std::as_const(cu.entries)) {
                const int ai = axisIndex.value(en.axis);
                cu.values[ai] = en.value;
                got[ai] = true;
            }
            for (int ai = 0; ai < n; ++ai)
                if (!got[ai] && cu.idAt.index >= 0)
                    problem(r, cu.idAt.index, cu.idAt.from, int(cu.id.size()),
                            tr("%1 has no value for axis %2. Add %2: 3 inside its braces").arg(cu.id, axes[ai].id));
        } else {
            for (int ai = 0; ai < n && ai < cu.entries.size(); ++ai) cu.values[ai] = cu.entries[ai].value;
            if (cu.idAt.index >= 0 && cu.entries.size() != n && n > 0)
                note(r, cu.idAt.index, cu.idAt.from, int(cu.id.size()),
                     cu.entries.size() > n ? tr("Skipped: %1 has %2 values for %3 axes, so the last %4 aren't drawn.").arg(cu.id).arg(cu.entries.size()).arg(n).arg(cu.entries.size() - n)
                                           : tr("%1 has %2 values for %3 axes: the rest count as the lowest.").arg(cu.id).arg(cu.entries.size()).arg(n));
        }
        for (int ai = 0; ai < n; ++ai) {
            highest = any ? std::max(highest, cu.values[ai]) : cu.values[ai];
            any = true;
        }
    }
    const double lo = hasMin ? minV : 0;
    double hi = hasMax ? maxV : (any ? highest : 1);
    if (hi <= lo) hi = lo + 1;

    // The web: rings, spokes, axis names; then the curves, see-through, outlined
    const qreal R = 170;
    auto dir = [&](int k) {
        const double ang = 2 * kPi * k / std::max(1, n) - kPi / 2;
        return QPointF(std::cos(ang), std::sin(ang));
    };
    for (int t = 1; t <= ticks; ++t) {
        const qreal rr = R * t / ticks;
        Item ring;
        if (polygonRings && n >= 3) {
            QList<QPointF> pts;
            for (int k = 0; k < n; ++k) pts << dir(k) * rr;
            ring = polygon(QStringLiteral("ring:%1").arg(t), pts);
        } else ring = box(Type::Ellipse, QStringLiteral("ring:%1").arg(t), QRectF(-rr, -rr, 2 * rr, 2 * rr));
        ring.e.stroke = kMuted;
        ring.e.width = 1;
        ring.e.opacity = t == ticks ? 0.7 : 0.4;
        r.items << ring;
    }
    qreal labelRoom = 0;
    QList<Item> labels;
    for (int k = 0; k < n; ++k) {
        const QString key = QStringLiteral("a:") + axes[k].id;
        Item spoke = line(key, QPointF(0, 0), dir(k) * R);
        spoke.e.stroke = kMuted;
        spoke.e.width = 1.2;
        spoke.e.opacity = 0.7;
        tie(spoke, axes[k].label.index >= 0 ? axes[k].label : axes[k].idAt);
        r.items << spoke;
        const QPointF d = dir(k);
        Qt::Alignment align = d.x() > 0.3 ? Qt::AlignLeft : d.x() < -0.3 ? Qt::AlignRight : Qt::AlignHCenter;
        align |= d.y() < -0.3 ? Qt::AlignBottom : d.y() > 0.3 ? Qt::AlignTop : Qt::AlignVCenter;
        const QString text = axes[k].label.text.isEmpty() ? axes[k].id : axes[k].label.text;
        Item w = wordsAt(key + QStringLiteral("/label"), text, d * (R + 14), align, o, kLabel);
        if (axes[k].label.index >= 0) tie(w, axes[k].label);
        else tieLine(w, axes[k].idAt.index);
        labelRoom = std::max(labelRoom, w.e.box.right());
        labels << w;
    }
    QSet<QString> used;
    QStringList curveKeys;
    for (const Curve &cu : std::as_const(curves)) curveKeys << uniqueKey(used, QStringLiteral("n:") + cu.id);
    if (n >= 3) {
        // All the see-through areas first, then every outline over them
        QList<Item> outlines;
        for (int c = 0; c < curves.size(); ++c) {
            QList<QPointF> pts;
            for (int k = 0; k < n; ++k) pts << dir(k) * (R * std::clamp((curves[c].values[k] - lo) / (hi - lo), 0.0, 1.0));
            Item area = polygon(curveKeys[c], pts);
            fillOnly(area, midFill(c), 0.22);
            Item outline = polygon(curveKeys[c] + QStringLiteral("/line"), pts);
            outline.e.stroke = strongInk(c);
            outline.e.width = 2.5;
            for (Item *it : {&area, &outline}) {
                tie(*it, curves[c].label.index >= 0 ? curves[c].label : curves[c].idAt);
                it->lines = curves[c].lines;
            }
            r.items << area;
            outlines << outline;
        }
        r.items << outlines;
    } else if (!curves.isEmpty())
        note(r, s.header, 0, 0, tr("A radar needs at least 3 axes to draw its curves: add axes like axis speed, looks, price"));
    r.items << labels;
    // The key
    if (legend && !curves.isEmpty()) {
        const qreal sw = 20;
        const qreal rowH = std::max<qreal>(textSize(QStringLiteral("Ag"), kLabel, o).height(), sw) + 8;
        const qreal lx = std::max(R + 40, labelRoom + 36);
        qreal y = -rowH * curves.size() / 2;
        for (int c = 0; c < curves.size(); ++c) {
            const QString &key = curveKeys[c];
            Item sq = filledRect(key + QStringLiteral("/key"), QRectF(lx, y + (rowH - sw) / 2, sw, sw), paler(midFill(c), 0.55));
            sq.e.stroke = strongInk(c);
            sq.e.width = 2;
            tieLine(sq, curves[c].idAt.index);
            r.items << sq;
            const QString text = curves[c].label.text.isEmpty() ? curves[c].id : curves[c].label.text;
            Item w = wordsAt(key + QStringLiteral("/name"), text, QPointF(lx + sw + 10, y + rowH / 2), Qt::AlignLeft | Qt::AlignVCenter, o, kLabel);
            tie(w, curves[c].label.index >= 0 ? curves[c].label : curves[c].idAt);
            r.items << w;
            y += rowH;
        }
    }
    if (axes.isEmpty() && r.ok()) note(r, s.header, 0, 0, tr("Nothing to draw yet: add axes and curves, like axis speed, looks, price and curve a{1, 2, 3}"));
    finish(r, s, title, o);
    r.summary = count(n, "axis", "axes") + QStringLiteral(" · ") + count(curves.size(), "curve", "curves");
    return r;
}

QString templateRadar()
{
    return QStringLiteral(
        "radar-beta\n"
        "    title Zirah desktop themes\n"
        "    axis contrast[\"Contrast\"], colour[\"Colour\"], depth[\"Depth\"]\n"
        "    axis speed[\"Speed\"], retro[\"Retro feel\"], night[\"At night\"]\n"
        "    curve frosted[\"Frosted\"]{4, 4, 5, 3, 1, 4}\n"
        "    curve unix[\"Unix Classic\"]{3, 2, 2, 5, 5, 3}\n"
        "    curve mono[\"Mono\"]{5, 1, 1, 5, 4, 5}\n"
        "    max 5\n"
        "    min 0\n"
        "    graticule polygon\n");
}

// ==== Treemap ==================================================================================

namespace
{
// Squarified treemap: rectangles for values (sorted largest first) filling `area`, as square as can be
QList<QRectF> squarify(const QList<double> &values, const QRectF &area)
{
    QList<QRectF> out;
    double total = 0;
    for (double v : values) total += v;
    if (total <= 0 || area.width() <= 0.5 || area.height() <= 0.5) {
        for (int i = 0; i < values.size(); ++i) out << QRectF(area.topLeft(), QSizeF(0, 0));
        return out;
    }
    const double scale = area.width() * area.height() / total;
    QRectF rest = area;
    const int n = int(values.size());
    int i = 0;
    while (i < n) {
        const double side = std::min(rest.width(), rest.height());
        if (side < 1e-6) {
            for (; i < n; ++i) out << QRectF(rest.topLeft(), QSizeF(0, 0));
            break;
        }
        int j = i;
        double rowSum = 0, best = std::numeric_limits<double>::max();
        while (j < n) {
            const double sum = rowSum + values[j] * scale;
            const double big = values[i] * scale, small = std::max(1e-12, values[j] * scale);
            const double worst = std::max(side * side * big / (sum * sum), sum * sum / (side * side * small));
            if (worst > best) break;
            best = worst;
            rowSum = sum;
            ++j;
        }
        const double thick = rowSum / side;
        if (rest.width() >= rest.height()) {
            qreal y = rest.top();
            for (int k = i; k < j; ++k) {
                const qreal h = values[k] * scale / thick;
                out << QRectF(rest.left(), y, thick, h);
                y += h;
            }
            rest.setLeft(rest.left() + thick);
        } else {
            qreal x = rest.left();
            for (int k = i; k < j; ++k) {
                const qreal w = values[k] * scale / thick;
                out << QRectF(x, rest.top(), w, thick);
                x += w;
            }
            rest.setTop(rest.top() + thick);
        }
        i = j;
    }
    return out;
}

struct BoxStyle {
    QColor fill, stroke;
    qreal width = -1;
    bool any() const { return fill.isValid() || stroke.isValid() || width > 0; }
};

// fill:#f96,stroke:#333,stroke-width:4px (commas or semicolons between)
BoxStyle readBoxStyle(Result &r, const QString &l, int index, int from, int to)
{
    BoxStyle st;
    QString text = l.mid(from, to - from);
    int start = 0;
    for (int k = 0; k <= text.size(); ++k) {
        if (k < text.size() && text[k] != QLatin1Char(',') && text[k] != QLatin1Char(';')) continue;
        const QString part = text.mid(start, k - start).trimmed();
        const int col = from + start + int(text.mid(start, k - start).indexOf(part));
        start = k + 1;
        if (part.isEmpty()) continue;
        const int c = int(part.indexOf(QLatin1Char(':')));
        const QString name = (c < 0 ? part : part.left(c)).trimmed().toLower();
        QString value = c < 0 ? QString() : part.mid(c + 1).trimmed();
        if (value.endsWith(QLatin1String("!important"))) value.chop(10);
        value = value.trimmed();
        if (name == QLatin1String("fill") || name == QLatin1String("stroke")) {
            const QColor colour = colourFrom(value);
            if (!colour.isValid()) note(r, index, col, int(part.size()), tr("Skipped: “%1” isn't a colour, like #FDE68A").arg(value));
            else if (name == QLatin1String("fill")) st.fill = colour;
            else st.stroke = colour;
        } else if (name == QLatin1String("stroke-width")) {
            if (value.endsWith(QLatin1String("px"))) value.chop(2);
            double v = 0;
            if (number(value, &v) && v > 0) st.width = std::clamp(v, 0.5, 12.0);
            else note(r, index, col, int(part.size()), tr("Skipped: stroke-width takes a size, like stroke-width: 2px"));
        } else {
            note(r, index, col, int(part.size()), tr("Skipped: Whiteboard takes fill, stroke and stroke-width here; words keep the board's type and colour."));
        }
    }
    return st;
}
}

Result readTreemap(const Source &s, const Options &o)
{
    Result r;
    plainHeader(r, s, QStringLiteral("treemap"));
    Words title;
    struct Node {
        Words name;
        double value = 0;
        bool leaf = false;
        int parent = -1;
        QList<int> kids;
        int level = 0;
        QString cls;
        int clsFrom = -1;
        QString key;
        int top = 0;
    };
    QList<Node> nodes;
    QList<int> roots;
    QHash<QString, BoxStyle> classes;
    // classDefs first (Mermaid reads them before the items)
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (!keywordAt(l, a, QLatin1String("classDef"))) continue;
        const int p = skipSpaces(l, a + 8);
        int ne = p;
        while (ne < e && !l[ne].isSpace() && l[ne] != QLatin1Char(';')) ++ne;
        if (ne == p) {
            problem(r, i, a, e - a, tr("A classDef needs a name and styles: classDef big fill:#FDE68A,stroke:#B45309"));
            continue;
        }
        classes.insert(l.mid(p, ne - p), readBoxStyle(r, l, i, ne, e));
    }
    QList<QPair<int, int>> stack;   // open sections: (node, indentation)
    bool capped = false;
    auto readClass = [&](const QString &l, int &p, int e, Node &n) {
        if (QStringView(l).sliced(std::min<int>(p, int(l.size()))).startsWith(QLatin1String(":::"))) {
            const int c = p + 3;
            int ce = c;
            while (ce < e && (l[ce].isLetterOrNumber() || l[ce] == QLatin1Char('_'))) ++ce;
            n.cls = l.mid(c, ce - c);
            n.clsFrom = p;
            p = skipSpaces(l, ce);
        }
    };
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title"))) {
            title = titleAt(s, i, a);
            continue;
        }
        if (keywordAt(l, a, QLatin1String("classDef"))) continue;
        if (nodes.size() >= 1500) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first 1500 items are drawn."));
            capped = true;
            continue;
        }
        Node n;
        n.level = a;
        int p;
        if (isQuote(l[a])) {
            const int q = quoteEnd(l, a);
            if (q < 0 || q > e) {
                problem(r, i, a, e - a, tr("The name starts with %1 but never ends. Add a %1 after it: \"Apps\" or \"Firefox\": 290").arg(l[a]));
                continue;
            }
            n.name = wordsIn(l, i, a, q);
            p = skipSpaces(l, q);
        } else {
            int k = a;
            while (k < e && l[k] != QLatin1Char(':') && l[k] != QLatin1Char(',')) ++k;
            n.name = wordsIn(l, i, a, k);
            p = k;
            note(r, i, a, std::max(1, n.name.to - a), tr("Mermaid wants names in quotes: \"%1\"").arg(n.name.text));
        }
        readClass(l, p, e, n);
        if (n.cls.isEmpty() && p < e && (l[p] == QLatin1Char(':') || l[p] == QLatin1Char(','))) {
            const int v = skipSpaces(l, p + 1);
            int ve = v;
            while (ve < e && !l[ve].isSpace() && !QStringView(l).sliced(ve).startsWith(QLatin1String(":::"))) ++ve;
            const QString token = l.mid(v, ve - v);
            if (token.isEmpty()) {
                problem(r, i, p, 1, tr("“%1” has no size after the colon. Add a number: \"%1\": 10").arg(n.name.text));
                continue;
            }
            QString clean = token;
            clean.remove(QLatin1Char('_'));
            if (clean.count(QLatin1Char(',')) && !clean.contains(QLatin1Char('.'))) clean.remove(QLatin1Char(','));
            double value = 0;
            if (!number(clean, &value)) {
                problem(r, i, v, ve - v, tr("“%1” isn't a number. A size is a number: \"%2\": 10").arg(token, n.name.text));
                continue;
            }
            if (value < 0) {
                problem(r, i, v, ve - v, tr("A size can't be negative. Use 0 or more: \"%1\": %2").arg(n.name.text, num(-value)));
                continue;
            }
            n.leaf = true;
            n.value = value;
            p = skipSpaces(l, ve);
            readClass(l, p, e, n);
        }
        if (p < e) {
            if (!n.leaf && n.cls.isEmpty() && !l.mid(p, e - p).trimmed().isEmpty() && l[p] != QLatin1Char(':'))
                problem(r, i, p, e - p, tr("Put a colon between the name and its size: \"%1\": %2").arg(n.name.text, l.mid(p, e - p).trimmed()));
            else note(r, i, p, e - p, tr("Skipped: nothing goes after the name, its size and its :::class."));
            if (!n.leaf && n.cls.isEmpty() && l[p] != QLatin1Char(':')) continue;
        }
        if (!n.cls.isEmpty() && !classes.contains(n.cls))
            note(r, i, n.clsFrom, int(n.cls.size()) + 3, tr("Skipped: there's no classDef %1.").arg(n.cls));
        // Where it goes, as in Mermaid: inside the nearest section above it that's indented less
        while (!stack.isEmpty() && stack.last().second >= n.level) stack.removeLast();
        const int self = int(nodes.size());
        if (!nodes.isEmpty() && nodes.last().leaf && n.level > nodes.last().level) {
            const Node &prev = nodes.last();
            note(r, i, a, n.name.to - a,
                 tr("“%1” has a size, so it can't hold “%2”: it goes into %3 instead. To put things inside “%1”, take away its size.")
                     .arg(prev.name.text, n.name.text, stack.isEmpty() ? tr("the top") : QStringLiteral("“%1”").arg(nodes[stack.last().first].name.text)));
        }
        n.parent = stack.isEmpty() ? -1 : stack.last().first;
        if (n.parent < 0) roots << self;
        else nodes[n.parent].kids << self;
        if (!n.leaf) stack << qMakePair(self, n.level);
        nodes << n;
    }
    // Sizes add up; keys from the path
    for (int k = int(nodes.size()) - 1; k >= 0; --k)
        if (nodes[k].parent >= 0) nodes[nodes[k].parent].value += nodes[k].value;
    QSet<QString> used;
    for (int k = 0; k < nodes.size(); ++k) {
        Node &n = nodes[k];
        const QString base = n.parent < 0 ? QStringLiteral("n:") + n.name.text : nodes[n.parent].key + QLatin1Char('>') + n.name.text;
        n.key = uniqueKey(used, base);
        // Colours follow the top sections (or, under a single top section, the ones inside it)
        const bool single = roots.size() == 1 && !nodes[roots.first()].leaf;
        if (n.parent < 0) n.top = int(roots.indexOf(k));
        else if (single && n.parent == roots.first()) n.top = int(nodes[n.parent].kids.indexOf(k));
        else n.top = nodes[n.parent].top;
        if (!n.leaf && n.kids.isEmpty())
            note(r, n.name.index, n.name.from, n.name.to - n.name.from,
                 tr("Skipped: “%1” is empty. Put items under it, indented more, or give it a size: \"%1\": 10").arg(n.name.text));
    }

    // Laid out inside each other: sections are labelled boxes holding their items
    const qreal W = 760, H = 480, pad = 6, gap = 3;
    const qreal headH = textSize(QStringLiteral("Ag"), kSmall, o).height() + 6;
    const qreal valueSize = kSmall;
    const qreal valueH = textSize(QStringLiteral("0"), valueSize, o).height();
    int leaves = 0, sections = 0;
    bool deep = false;
    std::function<void(const QList<int> &, const QRectF &, int)> lay = [&](const QList<int> &kids, const QRectF &area, int depth) {
        QList<int> list;
        for (int k : kids)
            if (nodes[k].value > 0) list << k;
        std::stable_sort(list.begin(), list.end(), [&](int p, int q) { return nodes[p].value > nodes[q].value; });
        QList<double> values;
        for (int k : list) values << nodes[k].value;
        const QList<QRectF> rects = squarify(values, area);
        for (int j = 0; j < list.size(); ++j) {
            const Node &n = nodes[list[j]];
            const QRectF rc = rects[j].adjusted(gap, gap, -gap, -gap);
            if (rc.width() < 2 || rc.height() < 2) continue;
            const BoxStyle st = classes.value(n.cls);
            const QColor base = softFill(n.top);
            if (n.leaf) {
                ++leaves;
                // The name as big as fits, its size under it
                qreal fs = 0;
                for (qreal size : {kLabel, kSmall, kTiny}) {
                    const qreal room = rc.width() - 16;
                    if (room <= 4) break;
                    const QSizeF t = textSize(n.name.text, size, o, room);
                    if (longestWord(n.name.text, size, o) <= room && t.height() <= rc.height() - 8) {
                        fs = size;
                        break;
                    }
                }
                Item cell = filledRect(n.key, rc, st.fill.isValid() ? st.fill : base, fs > 0 ? n.name.text : QString(), fs > 0 ? fs : kSmall);
                if (st.stroke.isValid()) cell.e.stroke = st.stroke;
                cell.e.width = st.width > 0 ? st.width : 1.5;
                cell.styled = st.any();
                tie(cell, n.name);
                r.items << cell;
                const qreal nameH = fs > 0 ? textSize(n.name.text, fs, o, rc.width() - 16).height() : 0;
                if (fs > 0 && nameH + valueH + 10 <= rc.height()) {
                    Item v = wordsAt(n.key + QStringLiteral("/value"), grouped(n.value), QPointF(rc.center().x(), rc.center().y() + nameH / 2),
                                     Qt::AlignHCenter | Qt::AlignTop, o, valueSize);
                    v.e.stroke = kMuted;
                    tieLine(v, n.name.index);
                    r.items << v;
                }
                continue;
            }
            ++sections;
            Item frame = filledRect(n.key, rc, st.fill.isValid() ? st.fill : paler(base, depth == 0 ? 0.6 : 0.3));
            if (st.stroke.isValid()) frame.e.stroke = st.stroke;
            frame.e.width = st.width > 0 ? st.width : (depth == 0 ? 2 : 1.5);
            frame.styled = st.any();
            tie(frame, n.name);
            r.items << frame;
            if (rc.height() >= headH + 2 && rc.width() >= 24) {
                Item t = wordsAt(n.key + QStringLiteral("/label"), n.name.text, QPointF(rc.left() + 8, rc.top() + 3), Qt::AlignLeft | Qt::AlignTop, o, kSmall);
                tie(t, n.name);
                r.items << t;
                if (t.e.box.right() + 60 < rc.right()) {
                    Item v = wordsAt(n.key + QStringLiteral("/value"), grouped(n.value), QPointF(t.e.box.right() + 8, t.e.box.center().y()),
                                     Qt::AlignLeft | Qt::AlignVCenter, o, kTiny);
                    v.e.stroke = kMuted;
                    tieLine(v, n.name.index);
                    r.items << v;
                }
            }
            const QRectF inner = rc.adjusted(pad - gap, headH, -(pad - gap), -(pad - gap));
            if (depth >= 24) deep = true;
            else if (inner.width() > 6 && inner.height() > 6) lay(n.kids, inner, depth + 1);
        }
    };
    lay(roots, QRectF(0, 0, W, H), 0);
    if (deep) note(r, s.header, 0, 0, tr("Skipped: items more than 24 sections deep aren't drawn."));
    int sized = 0;
    for (const Node &n : std::as_const(nodes)) sized += n.leaf && n.value > 0;
    if (sized > leaves && !deep)
        note(r, s.header, 0, 0, sized - leaves == 1 ? tr("Skipped: one item is too small to draw next to the others.")
                                                    : tr("Skipped: %1 items are too small to draw next to the others.").arg(sized - leaves));
    if (nodes.isEmpty() && r.ok()) note(r, s.header, 0, 0, tr("Nothing to draw yet: add sections and items below, like \"Apps\" and then, indented, \"Firefox\": 290"));
    finish(r, s, title, o);
    r.summary = count(sections, "section", "sections") + QStringLiteral(" · ") + count(leaves, "item", "items");
    return r;
}

QString templateTreemap()
{
    return QStringLiteral(
        "treemap-beta\n"
        "title Zirah image size by package group (MB)\n"
        "\"System\"\n"
        "    \"Kernel\": 140\n"
        "    \"Firmware\": 270\n"
        "    \"systemd and tools\": 90\n"
        "\"Desktop\"\n"
        "    \"Shell and apps\": 180\n"
        "    \"Qt libraries\": 210\n"
        "    \"Fonts and icons\": 160\n"
        "\"Apps\"\n"
        "    \"Firefox\": 290\n"
        "    \"Office\": 340\n"
        "    \"Media\": 120\n"
        "\"Language packs\": 210:::extra\n"
        "classDef extra fill:#E9D5FF,stroke:#7E22CE\n");
}

// ==== Packet ===================================================================================

Result readPacket(const Source &s, const Options &o)
{
    Result r;
    plainHeader(r, s, QStringLiteral("packet"));
    Words title;
    struct Field {
        int start = 0, end = 0;
        Words name;
    };
    QList<Field> fields;
    const int perRow = 32, maxRows = 200;
    int next = 0;
    bool capped = false;
    // Whole numbers: digits only, nothing silly
    auto whole = [](const QString &l, int at, int e, int *value) -> int {
        int k = at;
        qint64 v = 0;
        while (k < e && l[k] >= QLatin1Char('0') && l[k] <= QLatin1Char('9')) {
            v = std::min<qint64>(v * 10 + (l[k].unicode() - '0'), 1000000000);
            ++k;
        }
        *value = int(v);
        return k;
    };
    for (int i = s.header + 1; i < s.count(); ++i) {
        const QString &l = s.code[i];
        const int a = skipSpaces(l, 0), e = endOf(l);
        if (a >= e) continue;
        if (accessibility(s, i)) continue;
        if (keywordAt(l, a, QLatin1String("title"))) {
            title = titleAt(s, i, a);
            continue;
        }
        // 0-15: "Source port" | 106: "URG" | +16: "Window"
        int start = 0, end = 0, p = a;
        bool relative = false;
        if (l[a] == QLatin1Char('+')) {
            relative = true;
            const int d = skipSpaces(l, a + 1);
            int bits = 0;
            p = whole(l, d, e, &bits);
            if (p == d) {
                problem(r, i, a, std::max(1, e - a), tr("After + comes how many bits the field takes: +16: \"Window\""));
                continue;
            }
            if (bits < 1) {
                problem(r, i, a, p - a, tr("A field needs at least one bit: +1: \"Flag\""));
                continue;
            }
            start = next;
            end = int(std::min<qint64>(qint64(next) + bits - 1, 1000000000));
        } else if (l[a] >= QLatin1Char('0') && l[a] <= QLatin1Char('9')) {
            p = whole(l, a, e, &start);
            end = start;
            const int d = skipSpaces(l, p);
            if (d < e && l[d] == QLatin1Char('-')) {
                const int d2 = skipSpaces(l, d + 1);
                p = whole(l, d2, e, &end);
                if (p == d2) {
                    problem(r, i, d, std::max(1, e - d), tr("The bits need a last one after the dash: %1-%2: \"Name\"").arg(start).arg(start + 15));
                    continue;
                }
            }
        } else {
            note(r, i, a, e - a, tr("Skipped: not a field. Fields look like 0-15: \"Source port\" or +16: \"Window\""));
            continue;
        }
        const int rangeEnd = p;
        p = skipSpaces(l, p);
        if (p >= e || l[p] != QLatin1Char(':')) {
            problem(r, i, p, std::max(1, e - p), tr("A field needs a colon and then its name in quotes: %1: \"Name\"").arg(l.mid(a, rangeEnd - a)));
            continue;
        }
        const int q = skipSpaces(l, p + 1);
        Field f;
        if (q >= e) {
            problem(r, i, p, 1, tr("The field needs a name after the colon: %1: \"Name\"").arg(l.mid(a, rangeEnd - a)));
            continue;
        }
        if (isQuote(l[q])) {
            const int qe = quoteEnd(l, q);
            if (qe < 0 || qe > e) {
                problem(r, i, q, e - q, tr("The name starts with %1 but never ends. Add a %1 after it: %2: \"Name\"").arg(l[q]).arg(l.mid(a, rangeEnd - a)));
                continue;
            }
            f.name = wordsIn(l, i, q, qe);
            if (qe < e) note(r, i, qe, e - qe, tr("Skipped: nothing goes after the field's name."));
        } else {
            f.name = wordsIn(l, i, q, e);
            note(r, i, q, e - q, tr("Mermaid wants field names in quotes: \"%1\"").arg(f.name.text));
        }
        if (end < start) {
            problem(r, i, a, rangeEnd - a, tr("Bits %1–%2 run backwards. Write the smaller one first: %2-%1").arg(start).arg(end));
            continue;
        }
        const int bits = end - start + 1;
        auto fix = [&](int from) {
            return bits == 1 ? QStringLiteral("%1: \"%2\"").arg(from).arg(f.name.text)
                             : QStringLiteral("%1-%2: \"%3\"").arg(from).arg(qint64(from) + bits - 1).arg(f.name.text);
        };
        const QString which = bits == 1 ? tr("Bit %1").arg(start) : tr("Bits %1–%2").arg(start).arg(end);
        if (!relative && start < next) {
            problem(r, i, a, rangeEnd - a,
                    (bits == 1 ? tr("%1 is before %2, where the last field ended. Start at %2: %3") : tr("%1 start before %2, where the last field ended. Start at %2: %3"))
                        .arg(which).arg(next).arg(fix(next)));
            next = std::max(next, end + 1);
            continue;
        }
        if (!relative && start > next) {
            const QString fill = start - 1 == next ? QString::number(next) : QStringLiteral("%1–%2").arg(next).arg(start - 1);
            if (next == 0)
                problem(r, i, a, rangeEnd - a, tr("A packet starts at bit 0, but this field starts at %1. Start at 0: %2, or add a field for %3 first").arg(start).arg(fix(0), fill));
            else
                problem(r, i, a, rangeEnd - a,
                        (bits == 1 ? tr("%1 leaves a gap after %2, where the last field ended. Start at %3: %4, or add a field for %5 first")
                                   : tr("%1 leave a gap after %2, where the last field ended. Start at %3: %4, or add a field for %5 first"))
                            .arg(which).arg(next - 1).arg(next).arg(fix(next), fill));
            next = end + 1;
            continue;
        }
        next = end + 1;
        if (end >= perRow * maxRows) {
            if (!capped) note(r, i, a, e - a, tr("Skipped: only the first %1 rows (%2 bits) are drawn.").arg(maxRows).arg(perRow * maxRows));
            capped = true;
            if (start >= perRow * maxRows) continue;
            f.end = perRow * maxRows - 1;
        } else f.end = end;
        f.start = start;
        fields << f;
    }

    // Rows of 32 bits; a field running over rows is split, each part named
    const qreal bitW = 30, rowH = 52;
    const qreal numH = textSize(QStringLiteral("0123"), kTiny, o).height();
    const qreal stride = rowH + numH + 8;
    QSet<QString> used;
    int rows = 0;
    for (int fi = 0; fi < fields.size(); ++fi) {
        const Field &f = fields[fi];
        const QString key = uniqueKey(used, QStringLiteral("n:") + f.name.text);
        const QColor fill = cycle({softFill(0), softFill(1), softFill(2), softFill(3), softFill(4), softFill(5)}, fi);
        int part = 0;
        for (int from = f.start; from <= f.end; ++part) {
            const int row = from / perRow;
            const int to = std::min(f.end, row * perRow + perRow - 1);
            rows = std::max(rows, row + 1);
            const QRectF cell((from % perRow) * bitW, row * stride + numH + 4, (to - from + 1) * bitW, rowH);
            const QString segKey = part == 0 ? key : key + QStringLiteral("/part%1").arg(part + 1);
            // The name across the cell if it fits (smaller if need be), else turned upwards in a narrow one
            qreal fs = 0;
            for (qreal size : {kLabel, kSmall, kTiny}) {
                const qreal room = cell.width() - 16;
                if (room > 4 && longestWord(f.name.text, size, o) <= room + 4 && textSize(f.name.text, size, o, room).height() <= rowH - 6) {
                    fs = size;
                    break;
                }
            }
            const bool turned = fs == 0 && to - from < 4;
            Item c = filledRect(segKey, cell, fill, fs > 0 || !turned ? f.name.text : QString(), fs > 0 ? fs : kTiny);
            c.e.width = 1.5;
            tie(c, f.name);
            r.items << c;
            if (turned) {
                Item t = turnedWords(segKey + QStringLiteral("/label"), f.name.text, cell.center(), o, kTiny);
                tie(t, f.name);
                r.items << t;
            }
            // Bit numbers above the cell: first and last
            const qreal top = cell.top() - 2;
            if (from == to) {
                Item n = wordsAt(segKey + QStringLiteral("/from"), QString::number(from), QPointF(cell.center().x(), top), Qt::AlignHCenter | Qt::AlignBottom, o, kTiny);
                n.e.stroke = kMuted;
                r.items << n;
            } else {
                Item a = wordsAt(segKey + QStringLiteral("/from"), QString::number(from), QPointF(cell.left() + 3, top), Qt::AlignLeft | Qt::AlignBottom, o, kTiny);
                Item b = wordsAt(segKey + QStringLiteral("/to"), QString::number(to), QPointF(cell.right() - 3, top), Qt::AlignRight | Qt::AlignBottom, o, kTiny);
                a.e.stroke = b.e.stroke = kMuted;
                r.items << a << b;
            }
            from = to + 1;
        }
    }
    if (fields.isEmpty() && r.ok()) note(r, s.header, 0, 0, tr("Nothing to draw yet: add fields below, like 0-15: \"Source port\""));
    finish(r, s, title, o);
    r.summary = count(fields.size(), "field", "fields") + QStringLiteral(" · ") + count(rows, "row", "rows");
    return r;
}

QString templatePacket()
{
    return QStringLiteral(
        "packet-beta\n"
        "    title Zirah USB stick header\n"
        "    0-31: \"Magic: FRXU\"\n"
        "    32-39: \"Version\"\n"
        "    40: \"Signed\"\n"
        "    41: \"Live\"\n"
        "    42-47: \"Reserved\"\n"
        "    48-63: \"Header size\"\n"
        "    64-127: \"Image size in bytes\"\n"
        "    +32: \"Checksum offset\"\n"
        "    +16: \"Architecture\"\n"
        "    +16: \"Partitions\"\n");
}

}
