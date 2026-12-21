// Mermaid readers: Plans and maps: gantt, timeline, user journey, kanban and mind map.
//
// Each reader reads the lines into a small model first (keeping where every
// name sits on its line, for renaming and deleting from the board), then lays
// it out in the diagram's own coordinates. Nothing here trusts the text:
// counts are capped, loops are bounded, and every mistake says where it is
// and how to fix it.
#include "mermaid.h"

#include <QDate>
#include <QDateTime>
#include <QLocale>
#include <QObject>
#include <QPolygonF>
#include <QSet>
#include <QTime>
#include <QTimeZone>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace Wb::Mermaid
{
namespace
{
QString tr(const char *text) { return QObject::tr(text); }
// "1 task", "3 tasks"
QString trn(const char *one, const char *many, int n) { return QObject::tr(n == 1 ? one : many, nullptr, n); }

const QColor kMuted(0x47, 0x55, 0x69);
const QColor kFaint(0x94, 0xA3, 0xB8);
const QColor kRed(0xDC, 0x26, 0x26);
const QColor kInkDot(0x1E, 0x29, 0x3B);

constexpr int kMaxThings = 2000;    // tasks, periods, cards, ideas…
constexpr int kMaxLabel = 300;      // characters of any one label
// Filled boxes wider than this keep square corners: a sketchy fill on long
// round edges overshoots the outline (Rough::blobRound)
constexpr qreal kRoundUpTo = 240;

// Soft fills for sections and columns, in turn (no grey or red: done and critical have those)
const QList<QColor> &turnFills()
{
    static const QList<QColor> c = {QColor("#BFDBFE"), QColor("#BBF7D0"), QColor("#FDE68A"), QColor("#E9D5FF"),
                                    QColor("#A5F3FC"), QColor("#FBCFE8")};
    return c;
}
// Their stronger partners, for dots, bars and stripes
const QList<QColor> &strongColours()
{
    static const QList<QColor> c = {QColor("#3B82F6"), QColor("#10B981"), QColor("#F59E0B"), QColor("#8B5CF6"),
                                    QColor("#06B6D4"), QColor("#EC4899"), QColor("#EF4444"), QColor("#64748B")};
    return c;
}
QColor tint(const QColor &c, qreal towardsWhite)
{
    const qreal k = std::clamp<qreal>(towardsWhite, 0, 1);
    return QColor::fromRgbF(float(c.redF() + (1 - c.redF()) * k), float(c.greenF() + (1 - c.greenF()) * k),
                            float(c.blueF() + (1 - c.blueF()) * k));
}

QString clip(const QString &s) { return s.size() > kMaxLabel ? s.left(kMaxLabel) + QStringLiteral("…") : s; }

int leadingSpaces(const QString &l)
{
    int i = 0;
    while (i < l.size() && l[i].isSpace()) ++i;
    return i;
}

// [from, to) of `text` without the spaces around it
void trimSpan(const QString &text, int &from, int &to)
{
    while (from < to && text[from].isSpace()) ++from;
    while (to > from && text[to - 1].isSpace()) --to;
}

// One line of code after the kind: its words trimmed, where they start, and its indentation
struct Stmt {
    int line = 0;       // 1-based
    int col = 0;        // where `text` starts
    QString text;
};

// The lines after the header, with accessibility lines (accTitle, accDescr and accDescr { … }) left out quietly
QList<Stmt> statements(const Source &s)
{
    QList<Stmt> out;
    bool inBlock = false;
    for (int j = std::max(0, s.header + 1); j < s.count(); ++j) {
        const QString &l = s.code[j];
        if (inBlock) {
            if (l.contains(QLatin1Char('}'))) inBlock = false;
            continue;
        }
        const int lead = leadingSpaces(l);
        if (lead >= l.size()) continue;
        Stmt st;
        st.line = j + 1;
        st.col = lead;
        st.text = l.mid(lead).trimmed();
        if (st.text.startsWith(QLatin1String("accTitle")) || st.text.startsWith(QLatin1String("accDescr"))) {
            if (st.text.startsWith(QLatin1String("accDescr")) && st.text.contains(QLatin1Char('{')) && !st.text.contains(QLatin1Char('}')))
                inBlock = true;
            continue;
        }
        out << st;
    }
    return out;
}

// The statement starts with `word` (any case) and a space or the end: the rest and where it starts
bool keyword(const Stmt &st, QLatin1StringView word, QString *rest = nullptr, int *restCol = nullptr)
{
    if (!st.text.startsWith(word, Qt::CaseInsensitive)) return false;
    const int n = int(word.size());
    if (st.text.size() > n && !st.text[n].isSpace()) return false;
    int k = n;
    while (k < st.text.size() && st.text[k].isSpace()) ++k;
    if (rest) *rest = st.text.mid(k).trimmed();
    if (restCol) *restCol = st.col + k;
    return true;
}

// (at most a few hundred: garbage shouldn't bury the editor in messages)
void warn(Result &r, int line, int col, int len, const QString &message)
{
    if (r.diagnostics.size() < 300) r.diagnostics << Diagnostic{line, col, len, false, message};
}
void fail(Result &r, int line, int col, int len, const QString &message)
{
    if (r.diagnostics.size() < 300) r.diagnostics << Diagnostic{line, col, len, true, message};
}
void linksSkipped(Result &r, const Stmt &st)
{
    warn(r, st.line, st.col, int(st.text.size()), tr("Skipped: links and click actions never run on the board."));
}

QString uniqueKey(QHash<QString, int> &used, const QString &base)
{
    int &n = used[base];
    ++n;
    return n == 1 ? base : base + QLatin1Char('#') + QString::number(n);
}

// ---- titles ----
struct TitleInfo {
    QString text;
    int line = -1, from = -1, to = -1;
};

bool readTitle(const Stmt &st, TitleInfo *t)
{
    QString rest;
    int rc = 0;
    if (!keyword(st, QLatin1String("title"), &rest, &rc)) return false;
    t->text = cleanLabel(clip(rest));
    t->line = st.line;
    t->from = rc;
    t->to = rc + int(rest.size());
    return true;
}

// The title's room above the drawing (0: none)
qreal titleRoom(const TitleInfo &t, const Options &o) { return t.text.isEmpty() ? 0 : textSize(t.text, kTitle, o).height() + 22; }

void addTitle(Result &r, const TitleInfo &t, const Options &o, QPointF at)
{
    if (t.text.isEmpty()) return;
    r.title = t.text;
    Item it = words(QStringLiteral("title"), at, t.text, o, kTitle);
    it.line = t.line;
    if (t.line > 0) {
        it.labelFrom = t.from;
        it.labelTo = t.to;
        it.lines = {t.line};
    }
    r.items << it;
}

Item filled(Type type, const QString &key, const QRectF &rect, const QColor &fill, const QString &label = QString(), qreal fontSize = kLabel)
{
    Item it = box(type, key, rect, label, fontSize);
    it.e.fillKind = Fill::Solid;
    it.e.fill = fill;
    return it;
}

Item penLine(const QString &key, const QList<QPointF> &pts, qreal width, const QColor &colour)
{
    Item it;
    it.key = key;
    it.e.type = Type::Pen;
    it.e.points = pts;
    it.e.width = width;
    it.e.stroke = colour;
    it.e.fillKind = Fill::None;
    it.e.box = QPolygonF(pts).boundingRect();
    return it;
}

// A round dot (a pen stroke with no length): crisp in both styles
Item penDot(const QString &key, QPointF centre, qreal diameter, const QColor &colour)
{
    Item it = penLine(key, {centre - QPointF(0.25, 0), centre + QPointF(0.25, 0)}, diameter, colour);
    it.styled = true;
    return it;
}

void setPlace(Item &it, int line, int from, int to, const QList<int> &lines)
{
    it.line = line;
    it.labelFrom = from;
    it.labelTo = to;
    it.lines = lines;
}

// ---- nodes written like mind map ideas and kanban cards ----
enum class Shape { Plain, Square, Rounded, Circle, Bang, Cloud, Hexagon };
struct NodeText {
    QString id, label;
    int labelFrom = -1, labelTo = -1;   // the words' columns on the line (quotes included)
    Shape shape = Shape::Plain;
    int end = -1;                       // where the text after the node starts
    QString error;
    int errorCol = -1;
};

// `id[words]`, `id(words)`, `id((words))`, `id))words((`, `id)words(`, `id{{words}}` or just `words`, in l[from, to)
NodeText readNode(const QString &l, int from, int to)
{
    NodeText n;
    int i = from;
    while (i < to) {
        const QChar c = l[i];
        if (c == QLatin1Char('[') || c == QLatin1Char('(') || c == QLatin1Char(')') || c == QLatin1Char('{')) break;
        ++i;
    }
    if (i >= to) {
        int a = from, b = to;
        trimSpan(l, a, b);
        n.labelFrom = a;
        n.labelTo = b;
        n.label = cleanLabel(clip(l.mid(a, b - a)));
        n.id = n.label;
        n.end = to;
        return n;
    }
    int a = from, b = i;
    trimSpan(l, a, b);
    n.id = clip(l.mid(a, b - a));
    const QStringView rest = QStringView(l).mid(i, to - i);
    QString open, close;
    if (rest.startsWith(QLatin1String("(("))) { open = QStringLiteral("(("); close = QStringLiteral("))"); n.shape = Shape::Circle; }
    else if (rest.startsWith(QLatin1String("("))) { open = QStringLiteral("("); close = QStringLiteral(")"); n.shape = Shape::Rounded; }
    else if (rest.startsWith(QLatin1String("))"))) { open = QStringLiteral("))"); close = QStringLiteral("(("); n.shape = Shape::Bang; }
    else if (rest.startsWith(QLatin1String(")"))) { open = QStringLiteral(")"); close = QStringLiteral("("); n.shape = Shape::Cloud; }
    else if (rest.startsWith(QLatin1String("{{"))) { open = QStringLiteral("{{"); close = QStringLiteral("}}"); n.shape = Shape::Hexagon; }
    else if (rest.startsWith(QLatin1String("["))) { open = QStringLiteral("["); close = QStringLiteral("]"); n.shape = Shape::Square; }
    else {
        n.error = tr("A shape that starts with { needs two of them: %1{{words}}").arg(n.id.isEmpty() ? QStringLiteral("id") : n.id);
        n.errorCol = i;
        return n;
    }
    const int inner = i + int(open.size());
    // Words in quotes may hold the closing marks
    int search = inner;
    int q = inner;
    while (q < to && l[q].isSpace()) ++q;
    if (q < to && l[q] == QLatin1Char('"')) {
        const int endQuote = int(l.indexOf(QLatin1Char('"'), q + 1));
        if (endQuote > 0 && endQuote < to) search = endQuote + 1;
    }
    const int closeAt = int(l.indexOf(close, search));
    if (closeAt < 0 || closeAt + close.size() > to) {
        n.error = tr("The shape starts with %1 but never ends. Add %2 after the words: %3%1words%2")
                      .arg(open, close, n.id.isEmpty() ? QStringLiteral("id") : n.id);
        n.errorCol = i;
        return n;
    }
    int la = inner, lb = closeAt;
    trimSpan(l, la, lb);
    n.labelFrom = la;
    n.labelTo = lb;
    n.label = cleanLabel(clip(l.mid(la, lb - la)));
    if (n.id.isEmpty()) n.id = n.label;
    if (n.label.isEmpty()) n.label = n.id;
    n.end = closeAt + int(close.size());
    return n;
}

// Words in quotes may run over several lines (Mermaid's "`markdown`" strings):
// the line joined with the ones after it until its quotes close, at most 20
// lines on. `last` is the index of the last line taken.
QString joinedLine(const Source &s, int index, int *last)
{
    *last = index;
    QString l = s.code[index];
    qsizetype quotes = l.count(QLatin1Char('"'));
    for (int k = index + 1; quotes % 2 == 1 && k < s.count() && k <= index + 20; ++k) {
        l += QLatin1Char('\n') + s.code[k];
        quotes += s.code[k].count(QLatin1Char('"'));
        *last = k;
    }
    if (quotes % 2 == 1) {
        *last = index;   // never closed: just this line (its own mistake shows)
        return s.code[index];
    }
    return l;
}
}

// =============================================================================================
// Gantt
// =============================================================================================

namespace
{
namespace gantt
{
constexpr qint64 kDay = 86400000LL;
constexpr qint64 kLowest = -62135596800000LL;     // 0001-01-01
constexpr qint64 kHighest = 253402300799000LL;    // 9999-12-31
constexpr qint64 kLongest = 1000LL * 366 * kDay;  // a thousand years

qint64 floorDiv(qint64 a, qint64 b)
{
    qint64 q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}
QDateTime utc(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::UTC); }
qint64 msOf(const QDate &d, const QTime &t = QTime(0, 0)) { return QDateTime(d, t, QTimeZone::UTC).toMSecsSinceEpoch(); }
int weekdayOf(qint64 dayIndex) { return int(((dayIndex + 3) % 7 + 7) % 7) + 1; }   // 1 Monday … 7 Sunday
bool inRange(qint64 ms) { return ms >= kLowest && ms <= kHighest; }

int weekdayFrom(const QString &name)
{
    static const QStringList days = {"monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"};
    return int(days.indexOf(name.toLower())) + 1;   // 0: not a day
}

// ---- dates written in dayjs's tokens (dateFormat) ----
struct Tok {
    QString tok, lit;   // a token, or (tok empty) words that must be there as written
};

QList<Tok> tokensOf(const QString &format, QStringList *unknown)
{
    static const QStringList known = {"YYYY", "YY", "MMMM", "MMM", "MM", "M", "DD", "Do", "D", "HH", "H", "hh", "h",
                                      "mm", "m", "ss", "s", "SSS", "SS", "S", "A", "a", "X", "x", "ZZ", "Z"};
    QList<Tok> out;
    auto literal = [&](const QString &text) {
        if (!out.isEmpty() && out.last().tok.isEmpty()) out.last().lit += text;
        else out << Tok{QString(), text};
    };
    int i = 0;
    while (i < format.size()) {
        const QChar c = format[i];
        if (c == QLatin1Char('[')) {
            int j = int(format.indexOf(QLatin1Char(']'), i + 1));
            if (j < 0) j = int(format.size());
            literal(format.mid(i + 1, j - i - 1));
            i = j + 1;
            continue;
        }
        if (c.isLetter()) {
            bool matched = false;
            for (const QString &k : known)
                if (QStringView(format).mid(i).startsWith(k)) {
                    out << Tok{k, QString()};
                    i += int(k.size());
                    matched = true;
                    break;
                }
            if (!matched) {
                int j = i;
                while (j < format.size() && format[j] == c) ++j;
                if (unknown) *unknown << format.mid(i, j - i);
                i = j;
            }
            continue;
        }
        literal(QString(c));
        ++i;
    }
    return out;
}

bool readDate(const QList<Tok> &fmt, const QString &s, qint64 *out)
{
    if (fmt.isEmpty() || s.isEmpty() || s.size() > 64) return false;
    int pos = 0;
    int Y = 1970, Mo = 1, D = 1, H = 0, Mi = 0, Sec = 0, Ms = 0, ampm = -1, tzMinutes = 0;
    bool hour12 = false, isUnix = false;
    qint64 unixMs = 0;
    auto digits = [&](int minN, int maxN, int *v) {
        int n = 0;
        qint64 val = 0;
        while (pos < s.size() && n < maxN && s[pos] >= QLatin1Char('0') && s[pos] <= QLatin1Char('9')) {
            val = val * 10 + (s[pos].unicode() - '0');
            ++pos;
            ++n;
        }
        if (n < minN) return false;
        *v = int(val);
        return true;
    };
    auto names = [&](QLocale::FormatType type, int *v) {
        for (int m = 1; m <= 12; ++m) {
            const QString name = QLocale::c().monthName(m, type);
            if (QStringView(s).mid(pos).startsWith(name, Qt::CaseInsensitive)) {
                *v = m;
                pos += int(name.size());
                return true;
            }
        }
        return false;
    };
    for (const Tok &t : fmt) {
        if (t.tok.isEmpty()) {
            if (!QStringView(s).mid(pos).startsWith(t.lit)) return false;
            pos += int(t.lit.size());
            continue;
        }
        const QString &k = t.tok;
        bool ok = true;
        if (k == QLatin1String("YYYY")) ok = digits(4, 4, &Y);
        else if (k == QLatin1String("YY")) {
            int v = 0;
            ok = digits(2, 2, &v);
            Y = v + (v > 68 ? 1900 : 2000);
        } else if (k == QLatin1String("MMMM")) ok = names(QLocale::LongFormat, &Mo);
        else if (k == QLatin1String("MMM")) ok = names(QLocale::ShortFormat, &Mo);
        else if (k == QLatin1String("MM")) ok = digits(2, 2, &Mo);
        else if (k == QLatin1String("M")) ok = digits(1, 2, &Mo);
        else if (k == QLatin1String("DD")) ok = digits(2, 2, &D);
        else if (k == QLatin1String("D")) ok = digits(1, 2, &D);
        else if (k == QLatin1String("Do")) {
            ok = digits(1, 2, &D);
            for (const char *suffix : {"st", "nd", "rd", "th"})
                if (QStringView(s).mid(pos).startsWith(QLatin1String(suffix))) { pos += 2; break; }
        } else if (k == QLatin1String("HH")) ok = digits(2, 2, &H);
        else if (k == QLatin1String("H")) ok = digits(1, 2, &H);
        else if (k == QLatin1String("hh")) { ok = digits(2, 2, &H); hour12 = true; }
        else if (k == QLatin1String("h")) { ok = digits(1, 2, &H); hour12 = true; }
        else if (k == QLatin1String("mm")) ok = digits(2, 2, &Mi);
        else if (k == QLatin1String("m")) ok = digits(1, 2, &Mi);
        else if (k == QLatin1String("ss")) ok = digits(2, 2, &Sec);
        else if (k == QLatin1String("s")) ok = digits(1, 2, &Sec);
        else if (k == QLatin1String("SSS")) ok = digits(3, 3, &Ms);
        else if (k == QLatin1String("SS")) { ok = digits(2, 2, &Ms); Ms *= 10; }
        else if (k == QLatin1String("S")) { ok = digits(1, 1, &Ms); Ms *= 100; }
        else if (k == QLatin1String("A") || k == QLatin1String("a")) {
            const QStringView here = QStringView(s).mid(pos);
            if (here.startsWith(QLatin1String("am"), Qt::CaseInsensitive)) ampm = 0;
            else if (here.startsWith(QLatin1String("pm"), Qt::CaseInsensitive)) ampm = 1;
            else ok = false;
            pos += 2;
        } else if (k == QLatin1String("X") || k == QLatin1String("x")) {
            const bool negative = pos < s.size() && s[pos] == QLatin1Char('-');
            if (negative) ++pos;
            qint64 whole = 0;
            int n = 0;
            while (pos < s.size() && s[pos] >= QLatin1Char('0') && s[pos] <= QLatin1Char('9') && n < 16) {
                whole = whole * 10 + (s[pos].unicode() - '0');
                ++pos;
                ++n;
            }
            if (n == 0) return false;
            qint64 frac = 0;
            if (k == QLatin1String("X") && pos < s.size() && s[pos] == QLatin1Char('.')) {
                ++pos;
                int f = 0;
                while (pos < s.size() && s[pos] >= QLatin1Char('0') && s[pos] <= QLatin1Char('9')) {
                    if (f < 3) frac = frac * 10 + (s[pos].unicode() - '0');
                    ++f;
                    ++pos;
                }
                for (; f < 3; ++f) frac *= 10;
            }
            if (k == QLatin1String("X")) {
                if (whole > kHighest / 1000) return false;
                unixMs = whole * 1000 + frac;
            } else unixMs = whole;
            if (negative) unixMs = -unixMs;
            isUnix = true;
        } else if (k == QLatin1String("Z") || k == QLatin1String("ZZ")) {
            if (pos < s.size() && (s[pos] == QLatin1Char('Z') || s[pos] == QLatin1Char('z'))) {
                ++pos;
            } else if (pos < s.size() && (s[pos] == QLatin1Char('+') || s[pos] == QLatin1Char('-'))) {
                const int sign = s[pos] == QLatin1Char('-') ? -1 : 1;
                ++pos;
                int hh = 0, mm = 0;
                ok = digits(2, 2, &hh);
                if (ok && pos < s.size() && s[pos] == QLatin1Char(':')) ++pos;
                ok = ok && digits(2, 2, &mm);
                tzMinutes = sign * (hh * 60 + mm);
            } else ok = false;
        }
        if (!ok) return false;
    }
    if (pos != s.size()) return false;
    if (isUnix) {
        if (!inRange(unixMs)) return false;
        *out = unixMs;
        return true;
    }
    if (hour12) {
        if (H < 1 || H > 12) return false;
        if (ampm == 1 && H < 12) H += 12;
        if (ampm == 0 && H == 12) H = 0;
    } else if (ampm == 1 && H < 12) H += 12;
    if (Y < 1 || Y > 9999) return false;
    const QDate d(Y, Mo, D);
    const QTime t(H, Mi, Sec, Ms);
    if (!d.isValid() || !t.isValid()) return false;
    *out = msOf(d, t) - qint64(tzMinutes) * 60000;
    return inRange(*out);
}

// 6 January 2026 written in the diagram's own date format, for examples in messages
QString sampleDate(const QList<Tok> &fmt)
{
    static const QHash<QString, QString> sample = {
        {"YYYY", "2026"}, {"YY", "26"}, {"MMMM", "January"}, {"MMM", "Jan"}, {"MM", "01"}, {"M", "1"}, {"DD", "06"}, {"D", "6"},
        {"Do", "6th"}, {"HH", "09"}, {"H", "9"}, {"hh", "09"}, {"h", "9"}, {"mm", "00"}, {"m", "0"}, {"ss", "00"}, {"s", "0"},
        {"SSS", "000"}, {"SS", "00"}, {"S", "0"}, {"A", "AM"}, {"a", "am"}, {"X", "1767690000"}, {"x", "1767690000000"},
        {"ZZ", "+0000"}, {"Z", "+00:00"}};
    QString out;
    for (const Tok &t : fmt) out += t.tok.isEmpty() ? t.lit : sample.value(t.tok);
    return out.isEmpty() ? QStringLiteral("2026-01-06") : out;
}

// Dates as dateFormat says, or failing that the usual ISO ways
bool parseDate(const QList<Tok> &fmt, const QString &s, qint64 *out)
{
    if (readDate(fmt, s, out)) return true;
    static const QList<QList<Tok>> iso = [] {
        QList<QList<Tok>> l;
        for (const char *f : {"YYYY-MM-DD", "YYYY-MM-DD HH:mm", "YYYY-MM-DD HH:mm:ss", "YYYY-MM-DD[T]HH:mm", "YYYY-MM-DD[T]HH:mm:ss",
                              "YYYY-M-D"})
            l << tokensOf(QString::fromLatin1(f), nullptr);
        return l;
    }();
    for (const QList<Tok> &f : iso)
        if (readDate(f, s, out)) return true;
    return false;
}

// ---- lengths (3d, 2w, 12h…) and ticks ----
enum class Unit { Ms, Sec, Min, Hour, Day, Week, Month, Year };

double unitMs(Unit u)
{
    switch (u) {
    case Unit::Ms: return 1;
    case Unit::Sec: return 1000;
    case Unit::Min: return 60000;
    case Unit::Hour: return 3600000;
    case Unit::Day: return double(kDay);
    case Unit::Week: return 7.0 * kDay;
    case Unit::Month: return 30.436875 * kDay;
    case Unit::Year: return 365.2425 * kDay;
    }
    return double(kDay);
}

bool readLength(const QString &s, double *value, Unit *unit)
{
    int i = 0;
    while (i < s.size() && s[i] >= QLatin1Char('0') && s[i] <= QLatin1Char('9')) ++i;
    if (i == 0 || i > 12) return false;
    int j = i;
    if (j < s.size() && s[j] == QLatin1Char('.')) {
        int k = j + 1;
        while (k < s.size() && s[k] >= QLatin1Char('0') && s[k] <= QLatin1Char('9')) ++k;
        if (k == j + 1 || k - j > 7) return false;
        j = k;
    }
    bool ok = false;
    const double v = s.left(j).toDouble(&ok);
    if (!ok || !std::isfinite(v)) return false;
    const QString u = s.mid(j);
    if (u == QLatin1String("ms")) *unit = Unit::Ms;
    else if (u == QLatin1String("s")) *unit = Unit::Sec;
    else if (u == QLatin1String("m")) *unit = Unit::Min;
    else if (u == QLatin1String("h")) *unit = Unit::Hour;
    else if (u == QLatin1String("d")) *unit = Unit::Day;
    else if (u == QLatin1String("w")) *unit = Unit::Week;
    else if (u == QLatin1String("M")) *unit = Unit::Month;
    else if (u == QLatin1String("y")) *unit = Unit::Year;
    else return false;
    *value = v;
    return true;
}

bool addLength(qint64 start, double v, Unit u, qint64 *out)
{
    if (!(v >= 0) || v * unitMs(u) > double(kLongest)) return false;
    if (u == Unit::Month || u == Unit::Year) {
        const double months = u == Unit::Year ? v * 12 : v;
        const double whole = std::floor(months);
        const QDateTime moved = utc(start).addMonths(int(whole));
        if (!moved.isValid()) return false;
        *out = moved.toMSecsSinceEpoch() + qint64((months - whole) * 30.436875 * kDay);
    } else {
        *out = start + qint64(std::llround(v * unitMs(u)));
    }
    return inRange(*out);
}

struct Step {
    Unit unit = Unit::Day;
    int n = 1;
};

qint64 floorTo(qint64 t, Step s, int weekStart)
{
    const QDate d = utc(t).date();
    switch (s.unit) {
    case Unit::Ms:
    case Unit::Sec:
    case Unit::Min:
    case Unit::Hour: {
        const qint64 u = std::max<qint64>(1, qint64(unitMs(s.unit)) * s.n);
        return floorDiv(t, u) * u;
    }
    case Unit::Day: return floorDiv(t, kDay) * kDay;
    case Unit::Week: {
        const qint64 day = floorDiv(t, kDay);
        return (day - (weekdayOf(day) - weekStart + 7) % 7) * kDay;
    }
    case Unit::Month: return msOf(QDate(d.year(), ((d.month() - 1) / s.n) * s.n + 1, 1));
    case Unit::Year: return msOf(QDate(std::max(1, (d.year() / s.n) * s.n), 1, 1));
    }
    return t;
}

qint64 advance(qint64 t, Step s)
{
    if (s.unit == Unit::Month || s.unit == Unit::Year) {
        const QDateTime n = utc(t).addMonths(s.unit == Unit::Year ? s.n * 12 : s.n);
        return n.isValid() ? n.toMSecsSinceEpoch() : kHighest + 1;
    }
    return t + std::max<qint64>(1, qint64(unitMs(s.unit)) * s.n);
}

// d3's strftime words, as Mermaid's axisFormat uses them
QString formatAxis(qint64 ms, const QString &fmt)
{
    const QDateTime dt = utc(ms);
    const QDate d = dt.date();
    const QTime t = dt.time();
    const QLocale c = QLocale::c();
    QString out;
    for (int i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != QLatin1Char('%') || i + 1 >= fmt.size()) {
            out += fmt[i];
            continue;
        }
        QChar k = fmt[++i];
        QChar pad;
        if ((k == QLatin1Char('-') || k == QLatin1Char('_') || k == QLatin1Char('0')) && i + 1 < fmt.size()) {
            pad = k;
            k = fmt[++i];
        }
        auto num = [&](int v, int width) {
            if (pad == QLatin1Char('-')) return QString::number(v);
            return QString::number(v).rightJustified(width, pad == QLatin1Char('_') ? QLatin1Char(' ') : QLatin1Char('0'));
        };
        const int jan1 = QDate(d.year(), 1, 1).dayOfWeek();
        switch (k.unicode()) {
        case 'Y': out += QString::number(d.year()); break;
        case 'y': out += num(d.year() % 100, 2); break;
        case 'm': out += num(d.month(), 2); break;
        case 'd': out += num(d.day(), 2); break;
        case 'e': out += QString::number(d.day()); break;
        case 'b':
        case 'h': out += c.monthName(d.month(), QLocale::ShortFormat); break;
        case 'B': out += c.monthName(d.month(), QLocale::LongFormat); break;
        case 'a': out += c.dayName(d.dayOfWeek(), QLocale::ShortFormat); break;
        case 'A': out += c.dayName(d.dayOfWeek(), QLocale::LongFormat); break;
        case 'H': out += num(t.hour(), 2); break;
        case 'I': out += num(t.hour() % 12 == 0 ? 12 : t.hour() % 12, 2); break;
        case 'M': out += num(t.minute(), 2); break;
        case 'S': out += num(t.second(), 2); break;
        case 'L': out += num(t.msec(), 3); break;
        case 'p': out += t.hour() < 12 ? QStringLiteral("AM") : QStringLiteral("PM"); break;
        case 'j': out += num(d.dayOfYear(), 3); break;
        case 'U': out += num((d.dayOfYear() - 1 + jan1 % 7) / 7, 2); break;
        case 'W': out += num((d.dayOfYear() - 1 + (jan1 + 6) % 7) / 7, 2); break;
        case 'V': out += num(d.weekNumber(), 2); break;
        case 'q': out += QString::number((d.month() - 1) / 3 + 1); break;
        case 'u': out += QString::number(d.dayOfWeek()); break;
        case 'w': out += QString::number(d.dayOfWeek() % 7); break;
        case '%': out += QLatin1Char('%'); break;
        default:
            out += QLatin1Char('%');
            out += k;
            break;
        }
    }
    return out;
}

struct Excludes {
    bool weekends = false;
    int weekendFirst = 6;      // Saturday (and the day after)
    QSet<int> weekdays;
    QSet<qint64> days, included;
    bool any() const { return weekends || !weekdays.isEmpty() || !days.isEmpty(); }
    bool excluded(qint64 dayIndex) const
    {
        if (included.contains(dayIndex)) return false;
        const int wd = weekdayOf(dayIndex);
        if (weekends && (wd == weekendFirst || wd == weekendFirst % 7 + 1)) return true;
        return weekdays.contains(wd) || days.contains(dayIndex);
    }
};

struct Task {
    QString name, id, key;
    int line = 0, nameFrom = 0, nameTo = 0;
    int section = 0;
    bool done = false, active = false, crit = false, milestone = false, vert = false;
    enum class From { Previous, Date, After } from = From::Previous;
    qint64 startDate = 0;
    QStringList refs;
    QList<int> refCols;
    enum class To { Length, Date, Until } to = To::Length;
    double length = 0;
    int endCol = 0, endLen = 0;
    Unit unit = Unit::Day;
    qint64 endDate = 0;
    bool resolved = false, broken = false;
    qint64 start = 0, end = 0;
    int row = 0;
};

struct Section {
    QString name, key;
    int line = -1, from = -1, to = -1;
    QList<int> lines;
    int firstRow = 0, rows = 0, tasks = 0;
};
}
}

Result readGantt(const Source &s, const Options &o)
{
    using namespace gantt;
    Result r;
    TitleInfo title;
    QString dateFormat = QStringLiteral("YYYY-MM-DD");
    QList<Tok> fmt = tokensOf(dateFormat, nullptr);
    QString axisFormat;
    Step userStep;
    bool haveUserStep = false, inclusive = false, compact = false, topAxis = false;
    int weekStart = 7;
    Excludes ex;
    struct ListLine {
        Stmt st;
        QString rest;
        int restCol;
        bool include;
    };
    QList<ListLine> lists;   // excludes and includes, read once dateFormat is known
    QList<Task> tasks;
    QList<Section> sections;
    sections << Section();   // tasks before any section
    QHash<QString, int> used;

    const QList<Stmt> stmts = statements(s);
    for (const Stmt &st : stmts) {
        QString rest;
        int rc = 0;
        const bool hasColon = st.text.contains(QLatin1Char(':'));
        if (st.text.startsWith(QLatin1Char('#'))) continue;
        if (readTitle(st, &title)) continue;
        if (keyword(st, QLatin1String("dateFormat"), &rest, &rc)) {
            QStringList unknown;
            const QList<Tok> t = tokensOf(rest, &unknown);
            if (!unknown.isEmpty() || rest.isEmpty()) {
                warn(r, st.line, rc, int(rest.size()),
                     tr("Skipped: Whiteboard doesn’t read “%1” in dateFormat; dates are read as YYYY-MM-DD.").arg(unknown.join(QStringLiteral(", "))));
            } else {
                dateFormat = rest;
                fmt = t;
            }
            continue;
        }
        if (keyword(st, QLatin1String("axisFormat"), &rest, &rc)) {
            axisFormat = rest;
            continue;
        }
        if (keyword(st, QLatin1String("tickInterval"), &rest, &rc)) {
            static const QList<QPair<QString, Unit>> units = {{"millisecond", Unit::Ms}, {"second", Unit::Sec}, {"minute", Unit::Min},
                                                              {"hour", Unit::Hour},       {"day", Unit::Day},     {"week", Unit::Week},
                                                              {"month", Unit::Month}};
            int i = 0;
            while (i < rest.size() && rest[i] >= QLatin1Char('0') && rest[i] <= QLatin1Char('9')) ++i;
            bool ok = false;
            const int n = i > 0 && i <= 6 ? rest.left(i).toInt(&ok) : 0;
            bool found = false;
            for (const auto &u : units)
                if (ok && n > 0 && rest.mid(i) == u.first) {
                    userStep = Step{u.second, n};
                    found = true;
                }
            if (found) haveUserStep = true;
            else warn(r, st.line, rc, int(rest.size()), tr("Skipped: tickInterval “%1”: write it like 1day, 1week or 1month.").arg(clip(rest)));
            continue;
        }
        if (keyword(st, QLatin1String("excludes"), &rest, &rc) || keyword(st, QLatin1String("includes"), &rest, &rc)) {
            lists << ListLine{st, rest, rc, st.text.startsWith(QLatin1String("includes"), Qt::CaseInsensitive)};
            continue;
        }
        if (keyword(st, QLatin1String("weekday"), &rest, &rc)) {
            const int d = weekdayFrom(rest);
            if (d) weekStart = d;
            else warn(r, st.line, rc, int(rest.size()), tr("Skipped: “%1” isn’t a day of the week: write it like weekday monday.").arg(clip(rest)));
            continue;
        }
        if (keyword(st, QLatin1String("weekend"), &rest, &rc)) {
            const int d = weekdayFrom(rest);
            if (d == 5 || d == 6) ex.weekendFirst = d;
            else warn(r, st.line, rc, int(rest.size()), tr("Skipped: the weekend starts on friday or saturday: weekend friday."));
            continue;
        }
        if (keyword(st, QLatin1String("inclusiveEndDates"))) { inclusive = true; continue; }
        if (keyword(st, QLatin1String("topAxis"))) { topAxis = true; continue; }
        if (keyword(st, QLatin1String("todayMarker"))) continue;   // the board isn't live: no today line
        if (keyword(st, QLatin1String("displayMode"), &rest, &rc)) {
            compact = rest.compare(QLatin1String("compact"), Qt::CaseInsensitive) == 0;
            continue;
        }
        if (keyword(st, QLatin1String("click"))
            && (!hasColon || st.text.contains(QLatin1String(" href ")) || st.text.contains(QLatin1String(" call ")))) {
            linksSkipped(r, st);
            continue;
        }
        if (!hasColon && keyword(st, QLatin1String("section"), &rest, &rc)) {
            if (sections.size() >= 500) continue;
            Section sec;
            sec.name = cleanLabel(clip(rest));
            sec.line = st.line;
            sec.from = rc;
            sec.to = rc + int(rest.size());
            sec.lines = {st.line};
            sec.key = uniqueKey(used, QStringLiteral("s:") + sec.name);
            sections << sec;
            continue;
        }
        // A task: Name :tags, id, start, end
        const int colon = int(st.text.indexOf(QLatin1Char(':')));
        if (colon < 0) {
            fail(r, st.line, st.col, int(st.text.size()),
                 tr("A task needs a colon and how long it takes: %1 :3d").arg(clip(st.text)));
            continue;
        }
        if (tasks.size() >= kMaxThings) continue;
        Task t;
        t.line = st.line;
        int nf = 0, nt = colon;
        trimSpan(st.text, nf, nt);
        if (nt <= nf) {
            fail(r, st.line, st.col, 1, tr("The task needs a name before the colon: Write the plan :3d"));
            continue;
        }
        t.name = cleanLabel(clip(st.text.mid(nf, nt - nf)));
        t.nameFrom = st.col + nf;
        t.nameTo = st.col + nt;
        t.section = int(sections.size()) - 1;
        // The parts after the colon, with their columns
        struct Part {
            QString text;
            int col;
        };
        QList<Part> parts;
        int from = colon + 1;
        for (int i = colon + 1; i <= st.text.size(); ++i) {
            if (i == st.text.size() || st.text[i] == QLatin1Char(',') || st.text[i] == QLatin1Char(';')) {
                int a = from, b = i;
                trimSpan(st.text, a, b);
                parts << Part{st.text.mid(a, b - a), st.col + a};
                from = i + 1;
                if (i < st.text.size() && st.text[i] == QLatin1Char(';')) break;
            }
        }
        while (!parts.isEmpty()) {
            const QString w = parts.first().text.toLower();
            if (w == QLatin1String("done")) t.done = true;
            else if (w == QLatin1String("active")) t.active = true;
            else if (w == QLatin1String("crit")) t.crit = true;
            else if (w == QLatin1String("milestone")) t.milestone = true;
            else if (w == QLatin1String("vert")) t.vert = true;
            else break;
            parts.removeFirst();
        }
        if (parts.size() == 1 && parts.first().text.isEmpty()) parts.clear();
        if (parts.isEmpty()) {
            fail(r, st.line, st.col + colon, 1, tr("Add how long the task takes after the colon: %1 :3d").arg(t.name));
            continue;
        }
        Part startPart{QString(), -1}, endPart{QString(), -1};
        if (parts.size() == 1) endPart = parts[0];
        else if (parts.size() == 2) {
            startPart = parts[0];
            endPart = parts[1];
        } else {
            t.id = parts[0].text;
            startPart = parts[1];
            endPart = parts[2];
            if (parts.size() > 3)
                warn(r, st.line, parts[3].col, 0, tr("Skipped: a task takes an id, a start and an end; the rest is left out."));
        }
        bool bad = false;
        // Start: a date, after other tasks, or (nothing) after the one before
        if (startPart.col >= 0) {
            const QString w = startPart.text;
            if (w.startsWith(QLatin1String("after"), Qt::CaseInsensitive) && (w.size() == 5 || w[5].isSpace())) {
                t.from = Task::From::After;
                int i = 5;
                while (i < w.size()) {
                    while (i < w.size() && w[i].isSpace()) ++i;
                    const int a = i;
                    while (i < w.size() && !w[i].isSpace()) ++i;
                    if (i > a && t.refs.size() < 50) {
                        t.refs << w.mid(a, i - a);
                        t.refCols << startPart.col + a;
                    }
                }
                if (t.refs.isEmpty()) {
                    fail(r, st.line, startPart.col, int(w.size()), tr("Name the task this one starts after: after a1"));
                    bad = true;
                }
            } else if (parseDate(fmt, w, &t.startDate)) {
                t.from = Task::From::Date;
            } else {
                fail(r, st.line, startPart.col, int(std::max<qsizetype>(1, w.size())),
                     tr("“%1” isn’t a date in %2. Write a start date like %3, or after and a task’s id: after a1")
                         .arg(clip(w), dateFormat, sampleDate(fmt)));
                bad = true;
            }
        }
        // End: a length, a date, or until other tasks
        {
            const QString w = endPart.text;
            if (w.startsWith(QLatin1String("until"), Qt::CaseInsensitive) && (w.size() == 5 || w[5].isSpace())) {
                t.to = Task::To::Until;
                int i = 5;
                QStringList until;
                QList<int> cols;
                while (i < w.size()) {
                    while (i < w.size() && w[i].isSpace()) ++i;
                    const int a = i;
                    while (i < w.size() && !w[i].isSpace()) ++i;
                    if (i > a && until.size() < 50) {
                        until << w.mid(a, i - a);
                        cols << endPart.col + a;
                    }
                }
                if (until.isEmpty()) {
                    fail(r, st.line, endPart.col, int(w.size()), tr("Name the task this one runs until: until a2"));
                    bad = true;
                }
                // Kept after the start's references, marked by a leading "|"
                for (int k = 0; k < until.size(); ++k) {
                    t.refs << QLatin1Char('|') + until[k];
                    t.refCols << cols[k];
                }
            } else if (parseDate(fmt, w, &t.endDate)) {
                t.to = Task::To::Date;
                if (inclusive) t.endDate += kDay;
            } else if (readLength(w, &t.length, &t.unit)) {
                t.to = Task::To::Length;
                t.endCol = endPart.col;
                t.endLen = int(w.size());
            } else {
                fail(r, st.line, endPart.col, int(std::max<qsizetype>(1, w.size())),
                     w.isEmpty() ? tr("Add how long the task takes: 3d, 2w or 12h, or an end date like %1.").arg(sampleDate(fmt))
                                 : tr("“%1” isn’t a length or a date. Write a length like 3d, 2w or 12h, or an end date like %2.")
                                       .arg(clip(w), sampleDate(fmt)));
                bad = true;
            }
        }
        if (bad) continue;
        t.key = uniqueKey(used, QStringLiteral("t:") + (t.id.isEmpty() ? t.name : t.id));
        sections.last().lines << st.line;
        tasks << t;
    }

    // Excluded and included days, now that the date format is known
    // Items are split at commas, and at spaces too unless the piece is a date with a time in it
    for (const ListLine &l : lists) {
        const QString &w = l.rest;
        auto take = [&](const QString &item) {
            const QString low = item.toLower();
            qint64 when = 0;
            if (!l.include && low == QLatin1String("weekends")) ex.weekends = true;
            else if (!l.include && weekdayFrom(low)) ex.weekdays.insert(weekdayFrom(low));
            else if (parseDate(fmt, item, &when)) (l.include ? ex.included : ex.days).insert(floorDiv(when, kDay));
            else return false;
            return true;
        };
        int from = 0, pieces = 0;
        for (int i = 0; i <= w.size() && pieces < 400; ++i) {
            if (i < w.size() && w[i] != QLatin1Char(',')) continue;
            int a = from, b = i;
            from = i + 1;
            ++pieces;
            trimSpan(w, a, b);
            if (b <= a || take(w.mid(a, b - a))) continue;
            for (int k = a; k < b;) {
                while (k < b && w[k].isSpace()) ++k;
                const int c = k;
                while (k < b && !w[k].isSpace()) ++k;
                if (k == c) break;
                const QString item = w.mid(c, k - c);
                if (!take(item))
                    warn(r, l.st.line, l.restCol + c, int(item.size()),
                         l.include ? tr("Skipped: “%1” in includes isn’t a date.").arg(clip(item))
                                   : tr("Skipped: “%1” in excludes isn’t a date, weekends or a day of the week.").arg(clip(item)));
            }
        }
    }

    // Ids, and the tasks they name
    QHash<QString, int> byId;
    for (int i = 0; i < tasks.size(); ++i)
        if (!tasks[i].id.isEmpty() && !byId.contains(tasks[i].id)) byId.insert(tasks[i].id, i);
    for (Task &t : tasks)
        for (int k = 0; k < t.refs.size(); ++k) {
            const bool until = t.refs[k].startsWith(QLatin1Char('|'));
            const QString id = until ? t.refs[k].mid(1) : t.refs[k];
            if (byId.contains(id)) continue;
            QStringList known = byId.keys();
            known.sort();
            if (known.size() > 6) known = known.mid(0, 6) << QStringLiteral("…");
            fail(r, t.line, t.refCols[k], int(id.size()),
                 known.isEmpty() ? tr("There’s no task with the id “%1”. Give that task the id first: Plan :%1, 2026-01-05, 3d").arg(clip(id))
                                 : tr("There’s no task with the id “%1”. Use one of %2, or give a task that id: Plan :%1, 2026-01-05, 3d")
                                       .arg(clip(id), known.join(QStringLiteral(", "))));
            t.broken = true;
        }

    // When each task starts and ends (tasks may name ones further down: a few passes)
    const qint64 today = msOf(QDate::currentDate());
    bool allDaysOff = false;
    qint64 dayBudget = 2000000;   // days walked past exclusions, over all tasks
    for (int pass = 0; pass <= tasks.size() + 1; ++pass) {
        bool progress = false;
        for (int i = 0; i < tasks.size(); ++i) {
            Task &t = tasks[i];
            if (t.resolved || t.broken) continue;
            qint64 start = 0;
            bool ready = true;
            switch (t.from) {
            case Task::From::Previous:
                if (i == 0) start = today;
                else if (tasks[i - 1].resolved) start = tasks[i - 1].end;
                else if (tasks[i - 1].broken) {
                    t.broken = true;
                    ready = false;
                } else ready = false;
                break;
            case Task::From::Date: start = t.startDate; break;
            case Task::From::After: {
                bool first = true;
                for (const QString &ref : t.refs) {
                    if (ref.startsWith(QLatin1Char('|'))) continue;
                    const Task &o2 = tasks[byId.value(ref)];
                    if (o2.broken) t.broken = true;
                    if (!o2.resolved) {
                        ready = false;
                        break;
                    }
                    start = first ? o2.end : std::max(start, o2.end);
                    first = false;
                }
                break;
            }
            }
            if (!ready) continue;
            qint64 end = start;
            switch (t.to) {
            case Task::To::Date: end = t.endDate; break;
            case Task::To::Length:
                if (!addLength(start, t.length, t.unit, &end)) {
                    fail(r, t.line, t.endCol, t.endLen, tr("“%1” runs past the year 9999. Give it a shorter length.").arg(t.name));
                    t.broken = true;
                    continue;
                }
                // Excluded days don't count: the task runs on past them
                if (ex.any()) {
                    int run = 0;   // excluded days in a row: seven means every day is
                    for (qint64 d = start + kDay; d <= end && dayBudget > 0 && end < kHighest; d += kDay, --dayBudget) {
                        if (!ex.excluded(floorDiv(d, kDay))) {
                            run = 0;
                            continue;
                        }
                        end += kDay;
                        if (++run > 7 && ex.included.isEmpty()) {
                            allDaysOff = true;
                            break;
                        }
                    }
                }
                break;
            case Task::To::Until: {
                bool first = true;
                for (const QString &ref : t.refs) {
                    if (!ref.startsWith(QLatin1Char('|'))) continue;
                    const Task &o2 = tasks[byId.value(ref.mid(1))];
                    if (o2.broken) t.broken = true;
                    if (!o2.resolved) {
                        ready = false;
                        break;
                    }
                    end = first ? o2.start : std::min(end, o2.start);
                    first = false;
                }
                break;
            }
            }
            if (!ready || t.broken) continue;
            if (end < start) end = start;
            t.start = start;
            t.end = end;
            t.resolved = true;
            progress = true;
        }
        if (!progress) break;
    }
    if (allDaysOff) warn(r, 1, 0, 0, tr("Skipped: every day of the week is excluded, so lengths count every day; check excludes."));
    {
        QStringList waiting;
        int firstLine = 0;
        for (const Task &t : tasks)
            if (!t.resolved && !t.broken) {
                if (!firstLine) firstLine = t.line;
                waiting << (t.id.isEmpty() ? t.name : t.id);
            }
        if (!waiting.isEmpty())
            fail(r, firstLine, 0, 0,
                 tr("These tasks wait for each other: %1. Start one of them on a date instead.").arg(clip(waiting.join(QStringLiteral(", ")))));
    }

    // ---- layout -------------------------------------------------------------------------
    QList<int> shown;   // tasks drawn, in order
    QList<int> verts;
    qint64 lo = 0, hi = 0;
    bool any = false;
    for (int i = 0; i < tasks.size(); ++i) {
        const Task &t = tasks[i];
        if (!t.resolved) continue;
        (t.vert ? verts : shown) << i;
        lo = any ? std::min(lo, t.start) : t.start;
        hi = any ? std::max(hi, t.end) : t.end;
        any = true;
    }
    if (title.text.isEmpty() && !s.title.isEmpty()) title.text = s.title;
    const qreal titleH = titleRoom(title, o);
    if (!any) {
        addTitle(r, title, o, QPointF(0, 0));
        r.summary = tr("No tasks yet");
        return r;
    }
    if (hi - lo < 60000) {
        // One moment (milestones only): a day either side of a date, half an hour of a time
        const qint64 pad = floorDiv(lo, kDay) * kDay == lo ? kDay : 30 * 60000;
        lo -= pad;
        hi += pad;
    }
    const qint64 span = hi - lo;
    const double spanDays = double(span) / kDay;
    const qreal chartW = std::clamp<qreal>(spanDays * 40, 640, 1280);
    const qreal fs = kSmall;
    const qreal wordH = textSize(QStringLiteral("Ag"), fs, o).height();
    const qreal barH = std::max<qreal>(28, wordH + 10);
    const qreal rowH = barH + 12;

    // Rows: one per task, or packed per section in compact mode
    int rowCount = 0;
    for (int si = 0; si < sections.size(); ++si) {
        Section &sec = sections[si];
        sec.firstRow = rowCount;
        QList<qint64> rowEnds;
        for (int i : shown) {
            Task &t = tasks[i];
            if (t.section != si) continue;
            ++sec.tasks;
            int row = int(rowEnds.size());
            if (compact)
                for (int k = 0; k < rowEnds.size(); ++k)
                    if (rowEnds[k] <= t.start) {
                        row = k;
                        break;
                    }
            if (row == rowEnds.size()) rowEnds << t.end;
            else rowEnds[row] = std::max(rowEnds[row], t.end);
            t.row = sec.firstRow + row;
        }
        sec.rows = int(rowEnds.size());
        rowCount += sec.rows;
    }

    // The left column with the sections' names
    qreal nameColW = 0;
    for (const Section &sec : sections)
        if (sec.rows > 0 && !sec.name.isEmpty()) nameColW = std::max(nameColW, textSize(sec.name, kLabel, o).width());
    nameColW = nameColW > 0 ? std::min<qreal>(nameColW, 360) + 28 : 0;
    const qreal x0 = nameColW + 12;
    auto X = [&](qint64 t) { return x0 + qreal(double(t - lo) / double(span)) * chartW; };

    // Ticks
    Step step;
    {
        static const QList<Step> candidates = {
            {Unit::Min, 1},  {Unit::Min, 5},   {Unit::Min, 15},  {Unit::Min, 30},  {Unit::Hour, 1},  {Unit::Hour, 3},
            {Unit::Hour, 6}, {Unit::Hour, 12}, {Unit::Day, 1},   {Unit::Day, 2},   {Unit::Week, 1},  {Unit::Week, 2},
            {Unit::Month, 1}, {Unit::Month, 3}, {Unit::Month, 6}, {Unit::Year, 1},  {Unit::Year, 2},  {Unit::Year, 5},
            {Unit::Year, 10}, {Unit::Year, 20}, {Unit::Year, 50}, {Unit::Year, 100}, {Unit::Year, 250}, {Unit::Year, 1000}};
        const double maxTicks = std::max<double>(5, chartW / 90);
        step = candidates.last();
        for (const Step &c : candidates)
            if (double(span) / (unitMs(c.unit) * c.n) <= maxTicks) {
                step = c;
                break;
            }
        if (haveUserStep && double(span) / (unitMs(userStep.unit) * userStep.n) <= 80) step = userStep;
    }
    QList<qint64> ticks;
    for (qint64 t = floorTo(lo, step, weekStart); t <= hi && ticks.size() < 100; t = advance(t, step))
        if (t >= lo) ticks << t;
    QString tickFormat = axisFormat;
    if (tickFormat.isEmpty()) {
        if (step.unit == Unit::Year) tickFormat = QStringLiteral("%Y");
        else if (step.unit == Unit::Month) tickFormat = QStringLiteral("%b %Y");
        else if (step.unit == Unit::Day || step.unit == Unit::Week) tickFormat = QStringLiteral("%b %e");
        else tickFormat = span > kDay ? QStringLiteral("%b %e %H:%M") : QStringLiteral("%H:%M");
    }
    QStringList tickWords;
    qreal widest = 0;
    for (qint64 t : ticks) {
        tickWords << clip(formatAxis(t, tickFormat));
        widest = std::max(widest, textSize(tickWords.last(), fs, o).width());
    }
    int every = 1;
    if (ticks.size() > 1) {
        const qreal gap = chartW * qreal(double(ticks[1] - ticks[0]) / double(span));
        if (gap > 0) every = std::max(1, int(std::ceil((widest + 14) / gap)));
    }

    // Top to bottom: title, the top axis, the vertical markers' names, the rows, the axis
    qreal y = titleH;
    const qreal axisWordsH = wordH + 14;
    const qreal topAxisY = y + axisWordsH;
    if (topAxis) y += axisWordsH + 8;
    qreal vertWordsH = 0;
    for (int i : verts) vertWordsH = std::max(vertWordsH, textSize(tasks[i].name, fs, o).height() + 8);
    const qreal vertWordsY = y;
    y += vertWordsH;
    const qreal rowsTop = y;
    const qreal rowsBottom = rowsTop + std::max(1, rowCount) * rowH;

    QList<Item> bands, shading, grid, bars, labels, marks, axis;
    qreal right = x0 + chartW;
    // Where the bars are, by row (names beside a bar keep clear of the others in compact rows)
    std::vector<std::vector<std::pair<qreal, qreal>>> taken(size_t(std::max(1, rowCount)));
    for (int i : shown) {
        const Task &t = tasks[i];
        const qreal a = t.milestone ? X(t.start + (t.end - t.start) / 2) - barH / 2 : X(t.start);
        const qreal b = t.milestone ? a + barH : std::max(X(t.end), a + 6);
        if (t.row >= 0 && size_t(t.row) < taken.size()) taken[size_t(t.row)].emplace_back(a, b);
    }
    auto clear = [&](int row, qreal a, qreal b, qreal ownA) {
        if (row < 0 || size_t(row) >= taken.size()) return true;
        for (const auto &span : taken[size_t(row)])
            if (span.first != ownA && span.first < b && span.second > a) return false;
        return true;
    };
    // Bars and their names
    for (int i : shown) {
        const Task &t = tasks[i];
        const qreal top = rowsTop + t.row * rowH + (rowH - barH) / 2;
        QColor fill = turnFills()[3];   // to come: soft violet
        if (t.done) fill = QColor("#E2E8F0");
        else if (t.active) fill = QColor("#BFDBFE");
        else if (t.crit) fill = QColor("#FECACA");
        QRectF rect;
        Item bar;
        if (t.milestone) {
            const qreal cx = X(t.start + (t.end - t.start) / 2);
            rect = QRectF(cx - barH / 2, top, barH, barH);
            bar = filled(Type::Diamond, t.key, rect, t.done || t.active || t.crit ? fill : QColor("#FDE68A"));
        } else {
            const qreal a = X(t.start), b = X(t.end);
            rect = QRectF(a, top, std::max<qreal>(6, b - a), barH);
            bar = filled(Type::Rect, t.key, rect, fill);
            bar.e.fontSize = fs;
        }
        if (t.crit) {
            bar.e.stroke = kRed;
            bar.e.width = 2.5;
        }
        bar.styled = true;
        bar.groupKey = t.key;
        setPlace(bar, t.line, t.nameFrom, t.nameTo, {t.line});
        const QSizeF ws = textSize(t.name, fs, o);
        if (!t.milestone && ws.width() + 20 <= rect.width()) {
            bar.e.text = t.name;
        } else {
            QPointF at(rect.right() + 8, rect.center().y() - ws.height() / 2);
            const qreal leftX = rect.left() - 8 - ws.width();
            const bool rightFree = clear(t.row, at.x(), at.x() + ws.width(), rect.left());
            const bool leftFree = leftX >= x0 && clear(t.row, leftX, rect.left() - 8, rect.left());
            if (leftFree && (!rightFree || at.x() + ws.width() > x0 + chartW + 160)) at.setX(leftX);
            Item name = words(t.key + QStringLiteral("/name"), at, t.name, o, fs);
            name.groupKey = t.key;
            setPlace(name, t.line, t.nameFrom, t.nameTo, {t.line});
            right = std::max(right, name.e.box.right());
            labels << name;
        }
        bars << bar;
    }
    right += 16;
    // Section bands and names
    int turn = 0;
    for (int si = 0; si < sections.size(); ++si) {
        const Section &sec = sections[si];
        if (sec.rows == 0) continue;
        const QColor c = turnFills()[turn++ % turnFills().size()];
        const QString key = sec.key.isEmpty() ? QStringLiteral("s:") : sec.key;
        if (sec.name.isEmpty() && nameColW == 0 && sections.size() == 1) break;   // no sections at all: no bands
        Item band = filled(Type::Rect, key, QRectF(0, rowsTop + sec.firstRow * rowH, right, sec.rows * rowH), c);
        band.e.stroke = c;
        band.e.width = 1;
        band.e.opacity = 0.32;
        band.styled = true;
        band.groupKey = key;
        if (sec.line > 0) setPlace(band, sec.line, sec.from, sec.to, sec.lines);
        bands << band;
        if (!sec.name.isEmpty()) {
            const QSizeF ws = textSize(sec.name, kLabel, o);
            Item name = words(key + QStringLiteral("/name"), QPointF(12, rowsTop + sec.firstRow * rowH + (sec.rows * rowH - ws.height()) / 2),
                              sec.name, o, kLabel);
            name.groupKey = key;
            setPlace(name, sec.line, sec.from, sec.to, sec.lines);
            labels << name;
        }
    }
    // Excluded days, shaded (when days are wide enough to see)
    if (ex.any() && spanDays <= 200) {
        qint64 runStart = -1;
        int k = 0;
        for (qint64 d = floorDiv(lo, kDay); d <= floorDiv(hi, kDay) + 1 && shading.size() < 120; ++d) {
            const bool off = d <= floorDiv(hi - 1, kDay) && ex.excluded(d);
            if (off && runStart < 0) runStart = d;
            if (!off && runStart >= 0) {
                const qreal a = X(std::max(lo, runStart * kDay)), b = X(std::min(hi, d * kDay));
                if (b - a > 0.5) {
                    Item sh = filled(Type::Rect, QStringLiteral("off%1").arg(k++), QRectF(a, rowsTop, b - a, rowsBottom - rowsTop), QColor("#CBD5E1"));
                    sh.e.stroke = QColor("#CBD5E1");
                    sh.e.width = 1;
                    sh.e.opacity = 0.35;
                    sh.styled = true;
                    shading << sh;
                }
                runStart = -1;
            }
        }
    }
    // Grid lines, the axis, its ticks and words
    const qreal axisY = rowsBottom + 4;
    for (int k = 0; k < ticks.size(); ++k) {
        const qreal x = X(ticks[k]);
        Item g = line(QStringLiteral("grid%1").arg(k), QPointF(x, rowsTop), QPointF(x, rowsBottom));
        g.e.stroke = kFaint;
        g.e.width = 1;
        g.e.opacity = 0.5;
        g.styled = true;
        grid << g;
        for (bool top : {false, true}) {
            if (top && !topAxis) continue;
            const qreal ay = top ? topAxisY : axisY;
            Item tick = line(QString::fromLatin1(top ? "axis/top%1" : "axis/tick%1").arg(k), QPointF(x, ay), QPointF(x, top ? ay - 7 : ay + 7));
            tick.e.width = 1.5;
            axis << tick;
            if (k % every) continue;
            const QSizeF ws = textSize(tickWords[k], fs, o);
            Item w = words(QString::fromLatin1(top ? "axis/topw%1" : "axis/w%1").arg(k),
                           QPointF(x - ws.width() / 2, top ? ay - 9 - ws.height() : ay + 9), tickWords[k], o, fs);
            w.e.stroke = kMuted;
            w.styled = true;
            axis << w;
        }
    }
    axis.prepend(line(QStringLiteral("axis"), QPointF(x0, axisY), QPointF(x0 + chartW, axisY)));
    if (topAxis) axis.prepend(line(QStringLiteral("axis/top"), QPointF(x0, topAxisY), QPointF(x0 + chartW, topAxisY)));
    // Vertical markers
    for (int i : verts) {
        const Task &t = tasks[i];
        const qreal x = X(t.start);
        Item v = line(t.key, QPointF(x, rowsTop - 2), QPointF(x, rowsBottom + 2), Dash::Dashed);
        v.e.stroke = kRed;
        v.e.width = 2;
        v.styled = true;
        v.groupKey = t.key;
        setPlace(v, t.line, t.nameFrom, t.nameTo, {t.line});
        marks << v;
        const QSizeF ws = textSize(t.name, fs, o);
        Item name = words(t.key + QStringLiteral("/name"), QPointF(x - ws.width() / 2, vertWordsY), t.name, o, fs);
        name.e.stroke = kRed;
        name.styled = true;
        name.groupKey = t.key;
        setPlace(name, t.line, t.nameFrom, t.nameTo, {t.line});
        marks << name;
    }

    r.items << bands << shading << grid << marks << bars << labels << axis;
    addTitle(r, title, o, QPointF(0, 0));
    int named = 0, milestones = 0;
    for (const Section &sec : sections) named += sec.rows > 0 && !sec.name.isEmpty();
    for (int i : shown) milestones += tasks[i].milestone;
    QStringList parts;
    parts << trn("%n task", "%n tasks", int(shown.size()) - milestones);
    if (milestones) parts << trn("%n milestone", "%n milestones", milestones);
    if (named) parts << trn("%n section", "%n sections", named);
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateGantt()
{
    return QStringLiteral(
        "gantt\n"
        "    title Zirah 1.0 release plan\n"
        "    dateFormat YYYY-MM-DD\n"
        "    axisFormat %b %e\n"
        "    excludes weekends\n"
        "    section Image\n"
        "    mkosi build for arm64       :done, img1, 2026-01-05, 4d\n"
        "    x86_64 build and Secure Boot :active, img2, after img1, 5d\n"
        "    section Desktop\n"
        "    Shell, dock and top bar     :done, ui1, 2026-01-05, 6d\n"
        "    Whiteboard and Screenshot   :ui2, after ui1, 6d\n"
        "    section Security\n"
        "    Firewall prompts            :crit, sec1, after img2, 4d\n"
        "    USBGuard and AppArmor       :sec2, after sec1, 3d\n"
        "    section Release\n"
        "    USB Maker for Win and macOS :usb, after ui2, 5d\n"
        "    Release candidate           :milestone, rc, after sec2 usb, 0d\n"
        "    Freeze                      :vert, freeze, 2026-01-26, 0d\n");
}

// =============================================================================================
// Timeline
// =============================================================================================

Result readTimeline(const Source &s, const Options &o)
{
    struct Event {
        QString text, key;
        int line, from, to;
    };
    struct Period {
        QString text, key;
        int line, from, to;
        int section = -1;
        QList<Event> events;
        QList<int> lines;
    };
    struct Sec {
        QString name, key;
        int line, from, to;
        QList<int> lines;
        int first = -1, last = -1;
    };
    Result r;
    TitleInfo title;
    QList<Period> periods;
    QList<Sec> sections;
    QHash<QString, int> used;
    int events = 0;

    // Where a line splits: at each ':' with a space or the end after it, or a space before it
    auto split = [](const QString &t) {
        QList<QPair<int, int>> out;
        int from = 0;
        for (int i = 0; i < t.size(); ++i) {
            if (t[i] != QLatin1Char(':')) continue;
            const bool after = i + 1 >= t.size() || t[i + 1].isSpace();
            const bool before = i > 0 && t[i - 1].isSpace();
            if (!after && !before && i != 0) continue;
            out << qMakePair(from, i);
            from = i + 1;
            if (out.size() > 200) break;
        }
        out << qMakePair(from, int(t.size()));
        return out;
    };
    auto addEvent = [&](Period &p, const Stmt &st, int a, int b) {
        trimSpan(st.text, a, b);
        if (b <= a) return;
        if (p.events.size() >= 100 || events >= kMaxThings) return;
        Event e;
        e.text = cleanLabel(clip(st.text.mid(a, b - a)));
        e.line = st.line;
        e.from = st.col + a;
        e.to = st.col + b;
        e.key = uniqueKey(used, p.key + QStringLiteral("/e:") + e.text);
        p.events << e;
        ++events;
        if (!p.lines.contains(st.line)) p.lines << st.line;
    };

    for (const Stmt &st : statements(s)) {
        QString rest;
        int rc = 0;
        if (st.text.startsWith(QLatin1Char('#'))) continue;
        if (readTitle(st, &title)) continue;
        if (keyword(st, QLatin1String("section"), &rest, &rc)) {
            if (sections.size() >= 500) continue;
            Sec sec;
            sec.name = cleanLabel(clip(rest));
            sec.line = st.line;
            sec.from = rc;
            sec.to = rc + int(rest.size());
            sec.lines = {st.line};
            sec.key = uniqueKey(used, QStringLiteral("s:") + sec.name);
            sections << sec;
            continue;
        }
        const QList<QPair<int, int>> parts = split(st.text);
        if (st.text.startsWith(QLatin1Char(':'))) {
            // More events for the period above
            if (periods.isEmpty()) {
                fail(r, st.line, st.col, 1, tr("This event has no period before it. Write the period first: 2026 : First build"));
                continue;
            }
            for (int k = 1; k < parts.size(); ++k) addEvent(periods.last(), st, parts[k].first, parts[k].second);
            if (!sections.isEmpty() && sections.last().first >= 0) sections.last().lines << st.line;
            continue;
        }
        if (periods.size() >= kMaxThings) continue;
        Period p;
        int a = parts[0].first, b = parts[0].second;
        trimSpan(st.text, a, b);
        p.text = cleanLabel(clip(st.text.mid(a, b - a)));
        p.line = st.line;
        p.from = st.col + a;
        p.to = st.col + b;
        p.lines = {st.line};
        p.key = uniqueKey(used, QStringLiteral("p:") + p.text);
        if (!sections.isEmpty()) {
            p.section = int(sections.size()) - 1;
            Sec &sec = sections.last();
            if (sec.first < 0) sec.first = int(periods.size());
            sec.last = int(periods.size());
            sec.lines << st.line;
        }
        for (int k = 1; k < parts.size(); ++k) addEvent(p, st, parts[k].first, parts[k].second);
        periods << p;
    }
    if (title.text.isEmpty() && !s.title.isEmpty()) title.text = s.title;
    const qreal titleH = titleRoom(title, o);
    if (periods.isEmpty()) {
        addTitle(r, title, o, QPointF(0, 0));
        r.summary = tr("No periods yet");
        return r;
    }

    // Columns: each as wide as its words want, within reason
    const qreal wrap = 190, gap = 28;
    QList<qreal> widths, xs;
    qreal periodH = 0;
    for (const Period &p : periods) {
        const QSizeF ps = fitLabel(p.text, o, kLabel, QSizeF(140, 52), wrap);
        qreal w = ps.width();
        periodH = std::max(periodH, ps.height());
        for (const Event &e : p.events) w = std::max(w, fitLabel(e.text, o, kSmall, QSizeF(140, 40), wrap).width());
        widths << std::min<qreal>(w, 240);
    }
    qreal x = 0;
    for (qreal w : widths) {
        xs << x;
        x += w + gap;
    }
    const qreal totalW = x - gap;
    bool hasSections = false;
    qreal secH = 0;
    for (const Sec &sec : sections)
        if (sec.first >= 0) {
            hasSections = true;
            const qreal w = xs[sec.last] + widths[sec.last] - xs[sec.first];
            secH = std::max(secH, fitLabel(sec.name, o, kLabel, QSizeF(80, 44), std::max<qreal>(80, w - 20)).height());
        }
    const qreal top = titleH;
    const qreal periodY = top + (hasSections ? secH + 14 : 0);
    const qreal lineY = periodY + periodH + 34;
    const qreal eventsY = lineY + 34;

    QList<Item> bands, boxes, links, marks;
    int turn = 0;
    QHash<int, QColor> sectionColour;
    for (int si = 0; si < sections.size(); ++si) {
        const Sec &sec = sections[si];
        if (sec.first < 0) continue;
        const QColor c = turnFills()[turn++ % turnFills().size()];
        sectionColour.insert(si, c);
        const QRectF rect(xs[sec.first], top, xs[sec.last] + widths[sec.last] - xs[sec.first], secH);
        Item band = filled(Type::Rect, sec.key, rect, c, sec.name, kLabel);
        band.e.round = rect.width() <= kRoundUpTo;
        band.styled = true;
        setPlace(band, sec.line, sec.from, sec.to, sec.lines);
        bands << band;
    }
    // The line through time
    Item axis = line(QStringLiteral("axis"), QPointF(-16, lineY), QPointF(totalW + 36, lineY));
    axis.e.type = Type::Arrow;
    axis.e.ends = Ends::End;
    axis.e.width = 2.5;
    marks << axis;
    for (int i = 0; i < periods.size(); ++i) {
        const Period &p = periods[i];
        const QColor c = p.section >= 0 ? sectionColour.value(p.section, turnFills()[0]) : turnFills()[i % turnFills().size()];
        const QColor periodFill = p.section >= 0 ? tint(c, 0.45) : c;
        const QColor eventFill = tint(c, p.section >= 0 ? 0.75 : 0.6);
        const qreal w = widths[i], cx = xs[i] + w / 2;
        Item pb = filled(Type::Rect, p.key, QRectF(xs[i], periodY, w, periodH), periodFill, p.text, kLabel);
        pb.e.round = true;
        pb.styled = true;
        setPlace(pb, p.line, p.from, p.to, p.lines);
        boxes << pb;
        Item dot = filled(Type::Ellipse, p.key + QStringLiteral("/dot"), QRectF(cx - 7, lineY - 7, 14, 14), kInkDot);
        dot.styled = true;
        dot.groupKey = p.key + QStringLiteral("/dot");
        marks << dot;
        Item first = arrow(QStringLiteral("e:%1>%2#0").arg(p.key, dot.key), p.key, dot.key, QString(), false);
        first.fromAt = QPointF(0.5, 1);
        first.toAt = QPointF(0.5, 0);
        first.e.dash = Dash::Dashed;
        first.e.width = 1.5;
        links << first;
        QString prev = dot.key;
        qreal ey = eventsY;
        for (const Event &e : p.events) {
            const QSizeF es = fitLabel(e.text, o, kSmall, QSizeF(140, 40), w - 20);
            Item eb = filled(Type::Rect, e.key, QRectF(xs[i], ey, w, es.height()), eventFill, e.text, kSmall);
            eb.e.round = true;
            eb.e.width = 1.5;
            eb.styled = true;
            setPlace(eb, e.line, e.from, e.to, {e.line});
            boxes << eb;
            Item link = arrow(QStringLiteral("e:%1>%2#0").arg(prev, e.key), prev, e.key, QString(), false);
            link.fromAt = QPointF(0.5, 1);
            link.toAt = QPointF(0.5, 0);
            link.e.dash = Dash::Dashed;
            link.e.width = 1.5;
            links << link;
            prev = e.key;
            ey += es.height() + 14;
        }
    }
    r.items << bands << links << marks << boxes;
    addTitle(r, title, o, QPointF(0, 0));
    QStringList parts;
    parts << trn("%n period", "%n periods", int(periods.size()));
    if (events) parts << trn("%n event", "%n events", events);
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateTimeline()
{
    return QStringLiteral(
        "timeline\n"
        "    title Zirah milestones\n"
        "    section 2026 spring\n"
        "        March : First mkosi image boots in QEMU\n"
        "        April : Glass desktop : Dock and top bar\n"
        "        May : Notes and Files\n"
        "    section 2026 autumn\n"
        "        October : Firewall prompts : USBGuard\n"
        "        November : Screenshot\n"
        "                 : Whiteboard\n"
        "        December : USB Maker : Release candidate\n");
}

// =============================================================================================
// User journey
// =============================================================================================

Result readJourney(const Source &s, const Options &o)
{
    struct Step {
        QString name, key;
        int line, from, to;
        double score = 3;
        QStringList actors;
        int section = 0;
    };
    struct Sec {
        QString name, key;
        int line = -1, from = -1, to = -1;
        QList<int> lines;
        QList<int> steps;
    };
    Result r;
    TitleInfo title;
    QList<Step> steps;
    QList<Sec> sections;
    sections << Sec();
    QStringList actors;
    QHash<QString, int> used;

    for (const Stmt &st : statements(s)) {
        QString rest;
        int rc = 0;
        if (st.text.startsWith(QLatin1Char('#'))) continue;
        if (readTitle(st, &title)) continue;
        if (keyword(st, QLatin1String("section"), &rest, &rc)) {
            if (sections.size() >= 500) continue;
            Sec sec;
            sec.name = cleanLabel(clip(rest));
            sec.line = st.line;
            sec.from = rc;
            sec.to = rc + int(rest.size());
            sec.lines = {st.line};
            sec.key = uniqueKey(used, QStringLiteral("s:") + sec.name);
            sections << sec;
            continue;
        }
        const int colon = int(st.text.indexOf(QLatin1Char(':')));
        if (colon < 0) {
            fail(r, st.line, st.col, int(st.text.size()), tr("A step needs a score from 1 to 5 after a colon: %1: 5: Me").arg(clip(st.text)));
            continue;
        }
        if (steps.size() >= kMaxThings) continue;
        Step step;
        int a = 0, b = colon;
        trimSpan(st.text, a, b);
        if (b <= a) {
            fail(r, st.line, st.col, 1, tr("The step needs a name before the colon: Make tea: 5: Me"));
            continue;
        }
        step.name = cleanLabel(clip(st.text.mid(a, b - a)));
        step.line = st.line;
        step.from = st.col + a;
        step.to = st.col + b;
        const int second = int(st.text.indexOf(QLatin1Char(':'), colon + 1));
        int sa = colon + 1, sb = second < 0 ? int(st.text.size()) : second;
        trimSpan(st.text, sa, sb);
        const QString scoreText = st.text.mid(sa, sb - sa);
        bool ok = false;
        const double score = scoreText.toDouble(&ok);
        if (scoreText.isEmpty()) {
            fail(r, st.line, st.col + colon, 1, tr("Give the step a score from 1 (bad) to 5 (great) after the colon: %1: 5: Me").arg(step.name));
            continue;
        }
        if (!ok || !std::isfinite(score)) {
            fail(r, st.line, st.col + sa, int(scoreText.size()),
                 tr("“%1” isn’t a score. Use a number from 1 (bad) to 5 (great): %2: 4: Me").arg(clip(scoreText), step.name));
            continue;
        }
        if (score < 1 || score > 5) {
            fail(r, st.line, st.col + sa, int(scoreText.size()),
                 tr("Scores go from 1 (bad) to 5 (great); %1 is out of range. Use one of 1 to 5: %2: 5: Me").arg(clip(scoreText), step.name));
            continue;
        }
        step.score = score;
        if (second >= 0)
            for (const QString &w : st.text.mid(second + 1).split(QLatin1Char(','))) {
                const QString actor = clip(w.trimmed());
                if (actor.isEmpty() || step.actors.contains(actor) || step.actors.size() >= 20) continue;
                step.actors << actor;
                if (!actors.contains(actor) && actors.size() < 40) actors << actor;
            }
        step.section = int(sections.size()) - 1;
        step.key = uniqueKey(used, QStringLiteral("t:") + step.name);
        sections.last().lines << st.line;
        sections.last().steps << int(steps.size());
        steps << step;
    }
    if (title.text.isEmpty() && !s.title.isEmpty()) title.text = s.title;
    const qreal titleH = titleRoom(title, o);
    if (steps.isEmpty()) {
        addTitle(r, title, o, QPointF(0, 0));
        r.summary = tr("No steps yet");
        return r;
    }

    // Columns of equal width; sections a little apart
    qreal colW = 120, stepH = 52;
    for (const Step &st : steps) colW = std::max(colW, textSize(st.name, kLabel, o, 170).width() + 30);
    colW = std::min<qreal>(colW, 200);
    for (const Step &st : steps) stepH = std::max(stepH, textSize(st.name, kLabel, o, colW - 16).height() + 22);
    const qreal gap = 14, sectionGap = 16, x0 = 40;
    QList<qreal> xs(steps.size());
    {
        qreal x = x0;
        int lastSection = -1;
        for (int i = 0; i < steps.size(); ++i) {
            if (lastSection >= 0 && steps[i].section != lastSection) x += sectionGap;
            lastSection = steps[i].section;
            xs[i] = x;
            x += colW + gap;
        }
    }
    const qreal rightX = xs.last() + colW;
    bool named = false;
    qreal secH = 0;
    for (const Sec &sec : sections)
        if (!sec.steps.isEmpty() && !sec.name.isEmpty()) {
            named = true;
            const qreal w = xs[sec.steps.last()] + colW - xs[sec.steps.first()];
            secH = std::max(secH, textSize(sec.name, kLabel, o, std::max<qreal>(60, w - 16)).height() + 18);
        }
    secH = std::max<qreal>(secH, 40);
    const qreal top = titleH;
    const qreal stepY = top + (named ? secH + 10 : 0);
    const qreal dotsY = stepY + stepH + 10;
    const qreal scoreTop = dotsY + (actors.isEmpty() ? 0 : 12) + 22;
    const qreal levelGap = 42, faceD = 36;
    auto faceY = [&](double score) { return scoreTop + faceD / 2 + (5 - score) * levelGap; };
    const qreal scoreBottom = scoreTop + faceD + 4 * levelGap;

    QList<Item> heads, boxes, guides, path, faces, dots, legend;
    int turn = 0;
    QHash<int, QColor> colourOf;
    for (int si = 0; si < sections.size(); ++si) {
        const Sec &sec = sections[si];
        if (sec.steps.isEmpty()) continue;
        const QColor c = turnFills()[turn++ % turnFills().size()];
        colourOf.insert(si, c);
        if (sec.name.isEmpty()) continue;
        const QRectF rect(xs[sec.steps.first()], top, xs[sec.steps.last()] + colW - xs[sec.steps.first()], secH);
        Item h = filled(Type::Rect, sec.key, rect, c, sec.name, kLabel);
        h.e.round = rect.width() <= kRoundUpTo;
        h.styled = true;
        setPlace(h, sec.line, sec.from, sec.to, sec.lines);
        heads << h;
    }
    // Score levels, faint, with their numbers
    for (int v = 5; v >= 1; --v) {
        const qreal y = faceY(v);
        Item g = line(QStringLiteral("level%1").arg(v), QPointF(x0 - 8, y), QPointF(rightX + 8, y), Dash::Dotted);
        g.e.stroke = kFaint;
        g.e.width = 1.2;
        g.e.opacity = 0.7;
        g.styled = true;
        guides << g;
        const QSizeF ws = textSize(QString::number(v), kSmall, o);
        Item n = words(QStringLiteral("level%1/n").arg(v), QPointF(x0 - 18 - ws.width(), y - ws.height() / 2), QString::number(v), o, kSmall);
        n.e.stroke = kMuted;
        n.styled = true;
        guides << n;
    }
    QList<QPointF> through;
    auto actorColour = [&](const QString &a) { return strongColours()[int(actors.indexOf(a)) % strongColours().size()]; };
    for (int i = 0; i < steps.size(); ++i) {
        const Step &st = steps[i];
        const QColor c = colourOf.value(st.section, turnFills()[0]);
        Item b = filled(Type::Rect, st.key, QRectF(xs[i], stepY, colW, stepH), tint(c, 0.5), st.name, kLabel);
        b.e.round = true;
        b.styled = true;
        b.groupKey = st.key;
        setPlace(b, st.line, st.from, st.to, {st.line});
        boxes << b;
        // The people in this step, as dots under it
        const qreal cx = xs[i] + colW / 2;
        const qreal dotsW = st.actors.size() * 12 + (st.actors.size() - 1) * 5;
        for (int k = 0; k < st.actors.size(); ++k) {
            const QColor ac = actorColour(st.actors[k]);
            Item d = penDot(st.key + QStringLiteral("/a:") + st.actors[k], QPointF(cx - dotsW / 2 + k * 17 + 6, dotsY + 6), 12, ac);
            d.groupKey = st.key;
            dots << d;
        }
        // A face at the height of the score
        const qreal fy = faceY(st.score);
        through << QPointF(cx, fy);
        const QString fk = st.key + QStringLiteral("/face");
        const QColor fill = st.score >= 4 ? QColor("#BBF7D0") : st.score >= 3 ? QColor("#FDE68A") : QColor("#FECACA");
        Item f = filled(Type::Ellipse, fk, QRectF(cx - faceD / 2, fy - faceD / 2, faceD, faceD), fill);
        f.styled = true;
        f.groupKey = fk;
        setPlace(f, st.line, st.from, st.to, {st.line});
        faces << f;
        for (int k = 0; k < 2; ++k) {
            Item eye = penDot(fk + QStringLiteral("/eye%1").arg(k), QPointF(cx + (k ? 6 : -6), fy - 4.5), 4.5, kInkDot);
            eye.groupKey = fk;
            faces << eye;
        }
        QList<QPointF> mouth;
        if (st.score >= 4 || st.score <= 2) {
            const bool smile = st.score >= 4;
            const QPointF c0(cx, smile ? fy - 1 : fy + 13);
            const qreal rad = 9;
            for (int k = 0; k <= 8; ++k) {
                const qreal a = (smile ? 25.0 + k * 16.25 : 205.0 + k * 16.25) * M_PI / 180;
                mouth << c0 + QPointF(std::cos(a) * rad, std::sin(a) * rad);
            }
        } else {
            mouth << QPointF(cx - 7, fy + 7) << QPointF(cx + 7, fy + 7);
        }
        Item m = penLine(fk + QStringLiteral("/mouth"), mouth, 2, kInkDot);
        m.groupKey = fk;
        faces << m;
    }
    if (through.size() >= 2) {
        // Many points along each straight piece, so the pen's smoothing keeps it through every face
        QList<QPointF> dense;
        for (int k = 0; k + 1 < through.size(); ++k)
            for (int j = 0; j < 12; ++j) dense << through[k] + (through[k + 1] - through[k]) * (j / 12.0);
        dense << through.last();
        Item p = penLine(QStringLiteral("path"), dense, 2.5, kMuted);
        p.e.opacity = 0.45;
        p.styled = true;
        path << p;
    }
    // Who's who
    if (!actors.isEmpty()) {
        qreal lx = x0, ly = scoreBottom + 26;
        for (const QString &a : actors) {
            const QSizeF ws = textSize(a, kSmall, o);
            if (lx + 20 + ws.width() > std::max<qreal>(rightX, 400) && lx > x0) {
                lx = x0;
                ly += ws.height() + 10;
            }
            const QColor ac = actorColour(a);
            Item d = penDot(QStringLiteral("a:") + a, QPointF(lx + 7, ly + ws.height() / 2), 14, ac);
            d.groupKey = QStringLiteral("a:") + a;
            legend << d;
            Item w = words(QStringLiteral("a:") + a + QStringLiteral("/name"), QPointF(lx + 20, ly), a, o, kSmall);
            w.groupKey = d.groupKey;
            legend << w;
            lx += 20 + ws.width() + 28;
        }
    }
    r.items << heads << guides << path << boxes << dots << faces << legend;
    addTitle(r, title, o, QPointF(0, 0));
    QStringList parts;
    parts << trn("%n step", "%n steps", int(steps.size()));
    if (!actors.isEmpty()) parts << trn("%n person", "%n people", int(actors.size()));
    r.summary = parts.join(QStringLiteral(" · "));
    return r;
}

QString templateJourney()
{
    return QStringLiteral(
        "journey\n"
        "    title Installing Zirah from a USB stick\n"
        "    section Make the stick\n"
        "      Download Zirah USB Maker: 4: Sam\n"
        "      Pick the stick and write: 3: Sam\n"
        "      Check the copy: 5: Sam, USB Maker\n"
        "    section Start the install\n"
        "      Boot from the stick: 2: Sam\n"
        "      Choose language and disk: 4: Sam, Installer\n"
        "      Set a password: 3: Sam, Installer\n"
        "    section First login\n"
        "      Steel-gold login screen: 5: Sam\n"
        "      Desktop, dock and Firefox: 5: Sam\n");
}

// =============================================================================================
// Kanban
// =============================================================================================

Result readKanban(const Source &s, const Options &o)
{
    struct Card {
        QString id, label, key, ticket, assigned, priorityWord;
        int priority = -1;   // 0 very high … 3 very low
        int line, from, to;
        QList<int> lines;
    };
    struct Column {
        QString id, label, key;
        int line, from, to;
        QList<int> lines;
        QList<Card> cards;
    };
    Result r;
    QList<Column> columns;
    QHash<QString, int> used;
    int columnIndent = -1, cardCount = 0;
    const int start = std::max(0, s.header + 1);
    bool inAcc = false;
    for (int j = start; j < s.count(); ++j) {
        const QString &raw = s.code[j];
        const int lead = leadingSpaces(raw);
        if (inAcc) {
            if (raw.contains(QLatin1Char('}'))) inAcc = false;
            continue;
        }
        if (lead >= raw.size()) continue;
        const QString t = raw.mid(lead).trimmed();
        if (t.startsWith(QLatin1String("accTitle")) || t.startsWith(QLatin1String("accDescr"))) {
            if (t.startsWith(QLatin1String("accDescr")) && t.contains(QLatin1Char('{')) && !t.contains(QLatin1Char('}'))) inAcc = true;
            continue;
        }
        const int lineNo = j + 1;
        // Words in quotes may run on over the next lines
        int lastLine = j;
        const QString l = joinedLine(s, j, &lastLine);
        QList<int> metaLines;
        for (int k = j + 1; k <= lastLine; ++k) metaLines << k + 1;
        j = lastLine;
        int to = int(l.size());
        while (to > lead && l[to - 1].isSpace()) --to;
        // Details after the card: @{ ticket: 12, assigned: 'Sam', priority: 'High' }, maybe over several lines
        QString meta;
        int metaCol = -1;
        const int at = int(l.indexOf(QLatin1String("@{"), lead));
        if (at >= 0 && at < to) {
            metaCol = at;
            int close = int(l.indexOf(QLatin1Char('}'), at + 2));
            if (close >= 0) meta = l.mid(at + 2, close - at - 2);
            else {
                meta = l.mid(at + 2);
                int k = j + 1;
                for (; k < s.count() && k < j + 30; ++k) {
                    const int c = int(s.code[k].indexOf(QLatin1Char('}')));
                    metaLines << k + 1;
                    if (c >= 0) {
                        meta += QLatin1Char('\n') + s.code[k].left(c);
                        break;
                    }
                    meta += QLatin1Char('\n') + s.code[k];
                }
                if (k >= s.count() || k >= j + 30) {
                    fail(r, lineNo, at, 2, tr("The details start with @{ but never end. Add } after them: @{ priority: 'High' }"));
                    break;
                }
                j = k;
            }
            to = at;
        }
        const NodeText n = readNode(l, lead, to);
        if (!n.error.isEmpty()) {
            fail(r, lineNo, n.errorCol, 0, n.error);
            continue;
        }
        if (n.end >= 0) {
            int ra = n.end, rb = to;
            trimSpan(l, ra, rb);
            if (rb > ra) warn(r, lineNo, ra, rb - ra, tr("Skipped: “%1” after the card’s words.").arg(clip(l.mid(ra, rb - ra))));
        }
        if (columnIndent < 0 || lead <= columnIndent) {
            if (columnIndent < 0 || lead < columnIndent) columnIndent = lead;
            if (columns.size() >= 200) continue;
            Column c;
            c.id = n.id;
            c.label = n.label;
            c.line = lineNo;
            c.from = n.labelFrom;
            c.to = n.labelTo;
            if (c.to > raw.size()) c.from = c.to = -1;
            c.lines = {lineNo};
            c.lines << metaLines;
            c.key = uniqueKey(used, QStringLiteral("c:") + c.id);
            if (metaCol >= 0) warn(r, lineNo, metaCol, 0, tr("Skipped: details on a column; they go on cards."));
            columns << c;
            continue;
        }
        if (cardCount >= kMaxThings) continue;
        Card card;
        card.id = n.id;
        card.label = n.label;
        card.line = lineNo;
        card.from = n.labelFrom;
        card.to = n.labelTo;
        if (card.to > raw.size()) card.from = card.to = -1;   // words over several lines: renamed in the text only
        card.lines = {lineNo};
        card.lines << metaLines;
        card.key = uniqueKey(used, QStringLiteral("i:") + card.id);
        // key: value pairs, values bare or in quotes
        if (!meta.isEmpty()) {
            QString m = meta;
            m.replace(QLatin1Char('\n'), QLatin1Char(','));
            for (const QString &pair : m.split(QLatin1Char(','))) {
                const int colon = int(pair.indexOf(QLatin1Char(':')));
                if (colon < 0) continue;
                const QString k = pair.left(colon).trimmed().toLower();
                QString v = pair.mid(colon + 1).trimmed();
                if (v.size() >= 2 && (v.startsWith(QLatin1Char('\'')) || v.startsWith(QLatin1Char('"'))) && v.endsWith(v[0])) v = v.mid(1, v.size() - 2);
                v = clip(v);
                if (k == QLatin1String("ticket")) card.ticket = v;
                else if (k == QLatin1String("assigned")) card.assigned = v;
                else if (k == QLatin1String("label")) card.label = cleanLabel(v);
                else if (k == QLatin1String("priority")) {
                    static const QStringList levels = {"very high", "high", "low", "very low"};
                    card.priority = int(levels.indexOf(v.simplified().toLower()));
                    card.priorityWord = v;
                    if (card.priority < 0)
                        warn(r, lineNo, metaCol, 0, tr("Skipped: priority “%1”: use Very High, High, Low or Very Low.").arg(v));
                } else if (k == QLatin1String("icon"))
                    warn(r, lineNo, metaCol, 0, tr("Skipped: icons aren’t drawn on the board."));
            }
        }
        if (columns.isEmpty()) continue;
        columns.last().lines << card.lines;
        columns.last().cards << card;
        ++cardCount;
    }
    TitleInfo title;
    title.text = s.title;
    const qreal titleH = titleRoom(title, o);
    if (columns.isEmpty()) {
        addTitle(r, title, o, QPointF(0, 0));
        r.summary = tr("No columns yet");
        return r;
    }

    // Columns side by side, cards stacked in them
    const qreal pad = 12, gap = 24, cardGap = 14, metaFs = 14;
    qreal colW = 250;
    for (const Column &c : columns) colW = std::max(colW, textSize(c.label, kHeading, o).width() + 70);
    colW = std::min<qreal>(colW, 340);
    const qreal cardW = colW - 2 * pad;
    qreal headH = 0;
    for (const Column &c : columns) headH = std::max(headH, textSize(c.label, kHeading, o).height());
    const qreal top = titleH;
    const qreal cardsTop = top + pad + headH + 18;
    QList<qreal> heights;
    qreal tallest = 0;
    struct Placed {
        QRectF rect;
        qreal labelH = 0;
        QString meta;
    };
    QList<QList<Placed>> placed;
    for (const Column &c : columns) {
        QList<Placed> list;
        qreal y = cardsTop;
        for (const Card &card : c.cards) {
            Placed p;
            QStringList bits;
            if (!card.ticket.isEmpty()) bits << (card.ticket.front().isDigit() ? QStringLiteral("#") + card.ticket : card.ticket);
            if (!card.assigned.isEmpty()) bits << card.assigned;
            if (card.priority >= 0) bits << card.priorityWord;
            p.meta = bits.join(QStringLiteral(" · "));
            p.labelH = textSize(card.label, kLabel, o, cardW - 32).height();
            const qreal metaH = p.meta.isEmpty() ? 0 : textSize(p.meta, metaFs, o).height() + 6;
            p.rect = QRectF(0, y, cardW, std::max<qreal>(56, 14 + p.labelH + metaH + 16));
            y += p.rect.height() + cardGap;
            list << p;
        }
        placed << list;
        tallest = std::max(tallest, y - cardsTop);
    }
    const qreal colH = std::max<qreal>(200, cardsTop - top + tallest + pad);
    QList<Item> boxes, heads, cards;
    static const QList<QColor> priorityColours = {QColor("#DC2626"), QColor("#F59E0B"), QColor("#3B82F6"), QColor("#94A3B8")};
    for (int ci = 0; ci < columns.size(); ++ci) {
        const Column &c = columns[ci];
        const qreal x = ci * (colW + gap);
        // Colours in turn (amber, blue, violet…), and green for a column of finished work
        static const QList<int> order = {2, 0, 3, 4, 5};
        int pick = order[ci % order.size()];
        const QString low = c.label.toLower();
        for (const char *w : {"done", "complete", "finished", "shipped", "closed"})
            if (low.contains(QLatin1String(w))) pick = 1;
        const QColor soft = turnFills()[pick];
        const QColor strong = strongColours()[pick];
        Item b = filled(Type::Rect, c.key, QRectF(x, top, colW, colH), QColor("#F1F5F9"));
        b.e.stroke = QColor("#CBD5E1");
        b.e.width = 1.5;
        b.styled = true;
        b.groupKey = c.key;
        setPlace(b, c.line, c.from, c.to, c.lines);
        boxes << b;
        Item h = words(c.key + QStringLiteral("/title"), QPointF(x + pad + 4, top + pad), c.label, o, kHeading);
        h.groupKey = c.key;
        setPlace(h, c.line, c.from, c.to, c.lines);
        heads << h;
        const QString count = QString::number(c.cards.size());
        const QSizeF cs = textSize(count, kSmall, o);
        Item n = words(c.key + QStringLiteral("/count"), QPointF(x + colW - pad - 4 - cs.width(), top + pad + (headH - cs.height()) / 2), count, o, kSmall);
        n.e.stroke = kMuted;
        n.styled = true;
        n.groupKey = c.key;
        heads << n;
        Item bar = line(c.key + QStringLiteral("/bar"), QPointF(x + pad + 4, top + pad + headH + 6), QPointF(x + colW - pad - 4, top + pad + headH + 6));
        bar.e.stroke = strong;
        bar.e.width = 4;
        bar.styled = true;
        bar.groupKey = c.key;
        heads << bar;
        for (int k = 0; k < c.cards.size(); ++k) {
            const Card &card = c.cards[k];
            const Placed &p = placed[ci][k];
            const QRectF rect = p.rect.translated(x + pad, 0);
            Item note = filled(Type::Sticky, card.key, rect, soft, card.label, kLabel);
            note.styled = true;
            note.groupKey = card.key;
            setPlace(note, card.line, card.from, card.to, card.lines);
            cards << note;
            if (card.priority >= 0) {
                const QColor pc = priorityColours[card.priority];
                Item stripe = filled(Type::Rect, card.key + QStringLiteral("/priority"), QRectF(rect.left(), rect.top(), 6, rect.height()), pc);
                stripe.e.stroke = pc;
                stripe.e.width = 1;
                stripe.styled = true;
                stripe.groupKey = card.key;
                cards << stripe;
            }
            if (!p.meta.isEmpty()) {
                Item m = words(card.key + QStringLiteral("/meta"), QPointF(rect.left() + 16, rect.top() + 14 + p.labelH + 6), p.meta, o, metaFs);
                m.e.stroke = kMuted;
                m.styled = true;
                m.groupKey = card.key;
                cards << m;
            }
        }
    }
    r.items << boxes << heads << cards;
    addTitle(r, title, o, QPointF(0, 0));
    r.summary = trn("%n column", "%n columns", int(columns.size())) + QStringLiteral(" · ") + trn("%n card", "%n cards", cardCount);
    return r;
}

QString templateKanban()
{
    return QStringLiteral(
        "kanban\n"
        "  todo[To do]\n"
        "    dl[Zirah Downloads]@{ ticket: 41, priority: 'High' }\n"
        "    vpn[VPN and hotspot panel]@{ assigned: 'Sam', priority: 'Low' }\n"
        "    pk[Passkeys in Passwords]\n"
        "  doing[Doing]\n"
        "    wb[Mermaid on the Whiteboard]@{ ticket: 37, assigned: 'Shaf', priority: 'Very High' }\n"
        "    usb[USB Maker for macOS]@{ assigned: 'Sam' }\n"
        "  review[Review]\n"
        "    fw[Firewall prompts]@{ ticket: 29, priority: 'High' }\n"
        "  done[Done]\n"
        "    shot[Screenshot editor]\n"
        "    notes[Notes and Files]\n");
}

// =============================================================================================
// Mind map
// =============================================================================================

Result readMindmap(const Source &s, const Options &o)
{
    struct Idea {
        QString id, label, key;
        int line, from, to, indent, level = 0, parent = -1;
        Shape shape = Shape::Plain;
        QList<int> lines, kids;
        bool urgent = false, large = false;
        QSizeF size;
        QRectF rect;
    };
    Result r;
    QList<Idea> ideas;
    QHash<QString, int> used;
    QList<int> stack;   // the ideas above the current line
    constexpr int kDeepest = 40;
    bool tooDeep = false;

    auto classes = [&](Idea &idea, const QString &words, int line, int col) {
        for (const QString &c : words.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            if (c == QLatin1String("urgent")) idea.urgent = true;
            else if (c == QLatin1String("large")) idea.large = true;
            else warn(r, line, col, int(words.size()), tr("Skipped: class “%1”; Whiteboard knows urgent and large.").arg(clip(c)));
        }
        if (!idea.lines.contains(line)) idea.lines << line;
    };

    int skipThrough = -1;   // lines already read as part of words over several lines
    for (const Stmt &st : statements(s)) {
        if (st.line - 1 <= skipThrough) continue;
        int last = st.line - 1;
        const QString l = joinedLine(s, st.line - 1, &last);
        skipThrough = last;
        int to = st.col + int(st.text.size());
        if (last > st.line - 1) {
            to = int(l.size());
            while (to > st.col && l[to - 1].isSpace()) --to;
        }
        // Icons and classes belong to the idea above
        if (st.text.startsWith(QLatin1String("::icon("))) {
            warn(r, st.line, st.col, int(st.text.size()), tr("Skipped: icons aren’t drawn on the board."));
            if (!ideas.isEmpty() && !ideas.last().lines.contains(st.line)) ideas.last().lines << st.line;
            continue;
        }
        if (st.text.startsWith(QLatin1String(":::"))) {
            if (ideas.isEmpty()) warn(r, st.line, st.col, int(st.text.size()), tr("Skipped: a class needs an idea above it."));
            else classes(ideas.last(), st.text.mid(3).trimmed(), st.line, st.col + 3);
            continue;
        }
        if (keyword(st, QLatin1String("classDef"))) {
            warn(r, st.line, st.col, int(st.text.size()), tr("Skipped: classDef in mind maps; ideas take the board’s colours (urgent and large work)."));
            continue;
        }
        // The idea's words end where an icon or class written on the same line starts
        int end = to;
        for (const char *mark : {":::", "::icon("}) {
            const int m = int(l.indexOf(QLatin1String(mark), st.col));
            if (m >= 0 && m < end) end = m;
        }
        const NodeText n = readNode(l, st.col, end);
        if (!n.error.isEmpty()) {
            fail(r, st.line, n.errorCol, 0, n.error);
            continue;
        }
        if (n.end >= 0 && n.end < end) {
            int ra = n.end, rb = end;
            trimSpan(l, ra, rb);
            if (rb > ra) warn(r, st.line, ra, rb - ra, tr("Skipped: “%1” after the idea’s words.").arg(clip(l.mid(ra, rb - ra))));
        }
        if (ideas.size() >= kMaxThings) continue;
        Idea idea;
        idea.id = n.id;
        idea.label = n.label;
        idea.shape = n.shape;
        idea.line = st.line;
        idea.from = n.labelFrom;
        idea.to = n.labelTo;
        idea.indent = st.col;
        idea.lines = {st.line};
        for (int k = st.line; k <= last; ++k) idea.lines << k + 1;
        if (idea.to > s.code[st.line - 1].size()) idea.from = idea.to = -1;   // words over several lines: renamed in the text only
        while (!stack.isEmpty() && ideas[stack.last()].indent >= idea.indent) stack.removeLast();
        if (!ideas.isEmpty() && stack.isEmpty()) {
            fail(r, st.line, st.col, int(st.text.size()),
                 tr("A mind map has one root (“%1”). Indent this line more than the root so it branches from it.").arg(ideas.first().label));
            continue;
        }
        if (!stack.isEmpty()) {
            idea.parent = stack.last();
            idea.level = ideas[idea.parent].level + 1;
            if (idea.level > kDeepest) {
                // Kept at the deepest level allowed, under the idea there
                int p = idea.parent;
                while (ideas[p].level >= kDeepest) p = ideas[p].parent;
                idea.parent = p;
                idea.level = ideas[p].level + 1;
                tooDeep = true;
            }
        }
        if (end < to) {
            const QString after = l.mid(end, to - end).trimmed();
            if (after.startsWith(QLatin1String(":::"))) classes(idea, after.mid(3).trimmed(), st.line, end + 3);
            else warn(r, st.line, end, to - end, tr("Skipped: icons aren’t drawn on the board."));
        }
        idea.key = uniqueKey(used, QStringLiteral("n:") + idea.id);
        const int index = int(ideas.size());
        if (idea.parent >= 0) ideas[idea.parent].kids << index;
        ideas << idea;
        stack << index;
    }
    if (tooDeep) warn(r, 1, 0, 0, tr("Skipped: ideas deeper than %1 levels are drawn at level %1.").arg(kDeepest));
    // Deleting an idea takes the ideas branching from it along
    for (int i = int(ideas.size()) - 1; i >= 0; --i)
        if (ideas[i].parent >= 0)
            for (int l : ideas[i].lines)
                if (!ideas[ideas[i].parent].lines.contains(l)) ideas[ideas[i].parent].lines << l;

    TitleInfo title;
    title.text = s.title;
    if (ideas.isEmpty()) {
        addTitle(r, title, o, QPointF(0, 0));
        r.summary = tr("No ideas yet");
        return r;
    }

    // Sizes by level and shape
    for (Idea &idea : ideas) {
        qreal fs = idea.level == 0 ? 28 : idea.level == 1 ? 22 : 18;
        if (idea.large) fs *= 1.3;
        const QSizeF minimum = idea.level == 0 ? QSizeF(140, 64) : idea.level == 1 ? QSizeF(110, 46) : QSizeF(80, 38);
        const QSizeF t = textSize(idea.label, fs, o, 200);
        QSizeF sz;
        switch (idea.shape) {
        case Shape::Plain:
            if (idea.level == 0) sz = QSizeF(t.width() / 0.72 + 30, t.height() / 0.72 + 14);
            else sz = QSizeF(t.width() + 36, t.height() + 20);
            break;
        case Shape::Square:
        case Shape::Rounded: sz = QSizeF(t.width() + 36, t.height() + 20); break;
        case Shape::Circle: {
            // Words wrapped to be about as tall as wide, the circle just round them
            qreal best = 1e9;
            for (qreal k : {1.0, 0.8, 0.65, 0.5}) {
                const QSizeF w = textSize(idea.label, fs, o, std::max<qreal>(40, t.width() * k));
                best = std::min(best, std::max(w.width() + 10, w.height()));
            }
            const qreal d = best / 0.7 + 6;
            sz = QSizeF(d, d);
            break;
        }
        case Shape::Bang: sz = QSizeF(t.width() * 1.6 + 40, t.height() * 2.0 + 30); break;
        case Shape::Cloud: sz = QSizeF(t.width() / 0.62 + 30, t.height() / 0.5 + 20); break;
        case Shape::Hexagon: sz = QSizeF(t.width() + 70, t.height() + 24); break;
        }
        sz = sz.expandedTo(minimum);
        if (idea.shape == Shape::Circle) sz = QSizeF(std::max(sz.width(), sz.height()), std::max(sz.width(), sz.height()));
        idea.size = sz;
    }
    // Laid out the board's own way (Board::layoutMind): the root in the middle,
    // the first half of its branches to the right and the rest to the left,
    // each branch's ideas stacked beside it
    constexpr qreal kSiblingGap = 18;
    auto sideGap = [](int level) { return level <= 1 ? 96.0 : 64.0; };
    QList<qreal> heights(ideas.size(), -1);
    // Children always come after their parent: heights from the last idea back
    for (int i = int(ideas.size()) - 1; i >= 0; --i) {
        qreal sum = 0;
        for (int k : ideas[i].kids) sum += heights[k];
        if (!ideas[i].kids.isEmpty()) sum += kSiblingGap * (ideas[i].kids.size() - 1);
        heights[i] = std::max(ideas[i].size.height(), sum);
    }
    std::function<void(int, bool, qreal, qreal)> place = [&](int i, bool right, qreal x, qreal centreY) {
        Idea &idea = ideas[i];
        QRectF b(QPointF(), idea.size);
        if (right) b.moveLeft(x);
        else b.moveRight(x);
        b.moveTop(centreY - b.height() / 2);
        idea.rect = b;
        qreal total = 0;
        for (int k : idea.kids) total += heights[k];
        total += kSiblingGap * std::max<qsizetype>(0, idea.kids.size() - 1);
        qreal y = centreY - total / 2;
        for (int k : idea.kids) {
            place(k, right, right ? b.right() + sideGap(ideas[k].level) : b.left() - sideGap(ideas[k].level), y + heights[k] / 2);
            y += heights[k] + kSiblingGap;
        }
    };
    Idea &root = ideas[0];
    root.rect = QRectF(QPointF(-root.size.width() / 2, -root.size.height() / 2), root.size);
    // The first branches go right until that side holds about half the ideas' height
    int half = 0;
    {
        qreal total = 0, rightSum = 0;
        for (int k : root.kids) total += heights[k];
        while (half < root.kids.size() && (half == 0 || rightSum + heights[root.kids[half]] / 2 <= total / 2))
            rightSum += heights[root.kids[half++]];
        if (root.kids.size() > 1 && half == root.kids.size()) --half;
    }
    for (bool isRight : {true, false}) {
        const QList<int> side = isRight ? root.kids.mid(0, half) : root.kids.mid(half);
        qreal total = 0;
        for (int k : side) total += heights[k];
        total += kSiblingGap * 2 * std::max<qsizetype>(0, side.size() - 1);
        qreal y = -total / 2;
        for (int k : side) {
            place(k, isRight, isRight ? root.rect.right() + sideGap(1) : root.rect.left() - sideGap(1), y + heights[k] / 2);
            y += heights[k] + kSiblingGap * 2;
        }
    }

    // The ideas as board shapes; the board draws the branches between them
    static const QList<QColor> branchFills = {QColor("#BFDBFE"), QColor("#FECACA"), QColor("#BBF7D0"), QColor("#E9D5FF"),
                                              QColor("#A5F3FC"), QColor("#FBCFE8"), QColor("#FDE68A")};
    QRectF all;
    for (int i = 0; i < ideas.size(); ++i) {
        const Idea &idea = ideas[i];
        const qreal fs = (idea.level == 0 ? 28 : idea.level == 1 ? 22 : 18) * (idea.large ? 1.3 : 1);
        Type type = Type::Rect;
        bool round = false;
        switch (idea.shape) {
        case Shape::Plain:
            type = idea.level == 0 ? Type::Ellipse : Type::Rect;
            round = true;
            break;
        case Shape::Square: break;
        case Shape::Rounded: round = true; break;
        case Shape::Circle: type = Type::Ellipse; break;
        case Shape::Bang: type = Type::Polygon; break;
        case Shape::Cloud: type = Type::Symbol; break;
        case Shape::Hexagon: type = Type::Polygon; break;
        }
        Item it = box(type, idea.key, idea.rect, idea.label, fs);
        it.e.round = round;
        if (idea.shape == Shape::Cloud) it.e.symbol = QStringLiteral("cloud");
        if (idea.shape == Shape::Hexagon) it.e.points = {{0.15, 0}, {0.85, 0}, {1, 0.5}, {0.85, 1}, {0.15, 1}, {0, 0.5}};
        if (idea.shape == Shape::Bang)
            for (int k = 0; k < 16; ++k) {
                const qreal a = -M_PI / 2 + k * M_PI / 8, rad = k % 2 ? 0.36 : 0.5;
                it.e.points << QPointF(0.5 + std::cos(a) * rad, 0.5 + std::sin(a) * rad);
            }
        if (idea.level == 0) {
            it.e.fillKind = Fill::Solid;
            it.e.fill = QColor("#FDE68A");
            it.e.width = 2.4;
        } else if (idea.level == 1) {
            int branch = 0;
            for (int k = 0; k < root.kids.size(); ++k)
                if (root.kids[k] == i) branch = k;
            it.e.fillKind = Fill::Solid;
            it.e.fill = branchFills[branch % branchFills.size()];
        } else {
            it.e.width = 1.25;
        }
        if (idea.urgent) {
            it.e.fillKind = Fill::Solid;
            it.e.fill = QColor("#FECACA");
            it.e.stroke = kRed;
            it.styled = true;
        }
        if (idea.parent >= 0) it.parentKey = ideas[idea.parent].key;
        setPlace(it, idea.line, idea.from, idea.to, idea.lines);
        r.items << it;
        all = all.isNull() ? idea.rect : all.united(idea.rect);
    }
    addTitle(r, title, o, QPointF(all.left(), all.top() - titleRoom(title, o)));
    r.summary = trn("%n idea", "%n ideas", int(ideas.size()));
    return r;
}

QString templateMindmap()
{
    return QStringLiteral(
        "mindmap\n"
        "  root((Zirah desktop))\n"
        "    Glass shell\n"
        "      Top bar\n"
        "      Dock left, right or bottom\n"
        "      Six themes\n"
        "    Apps\n"
        "      Notes\n"
        "      (Files)\n"
        "      [Whiteboard]\n"
        "      Screenshot\n"
        "      )Firefox, themed(\n"
        "    sec{{Security}}\n"
        "      Firewall prompts\n"
        "      USBGuard\n"
        "      AppArmor\n"
        "    Zirah Terminal\n"
        "      zsh\n"
        "    ))Vault door logo((\n");
}

}
