// Figures: plot, scatter, bar and their titles, labels, legend and hold.
// Lines are the LCD's ink unless a colour is asked for.
#include "internal.h"

#include <QRegularExpression>

namespace calclang {

namespace {

// Colours that read on the green LCD glass; "" is the LCD's own ink.
bool colourByName(const QString &name, QString &colour)
{
    static const QHash<QString, QString> colours = {
        {QStringLiteral("red"), QStringLiteral("#B3261E")},     {QStringLiteral("r"), QStringLiteral("#B3261E")},
        {QStringLiteral("green"), QStringLiteral("#1B6E20")},   {QStringLiteral("g"), QStringLiteral("#1B6E20")},
        {QStringLiteral("blue"), QStringLiteral("#1D4ED8")},    {QStringLiteral("b"), QStringLiteral("#1D4ED8")},
        {QStringLiteral("orange"), QStringLiteral("#C2410C")},  {QStringLiteral("purple"), QStringLiteral("#6D28D9")},
        {QStringLiteral("cyan"), QStringLiteral("#0E7490")},    {QStringLiteral("c"), QStringLiteral("#0E7490")},
        {QStringLiteral("magenta"), QStringLiteral("#A21CAF")}, {QStringLiteral("m"), QStringLiteral("#A21CAF")},
        {QStringLiteral("yellow"), QStringLiteral("#A16207")},  {QStringLiteral("y"), QStringLiteral("#A16207")},
        {QStringLiteral("black"), QString()},                   {QStringLiteral("k"), QString()},
        {QStringLiteral("ink"), QString()},                     {QStringLiteral("white"), QString()},
        {QStringLiteral("w"), QString()},
    };
    const QString low = name.trimmed().toLower();
    auto it = colours.constFind(low);
    if (it != colours.cend()) {
        colour = *it;
        return true;
    }
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (hex.match(name.trimmed()).hasMatch()) {
        colour = name.trimmed().toUpper();
        return true;
    }
    return false;
}

bool colourFrom(const Value &v, QString &colour)
{
    if (v.isText())
        return colourByName(v.str(), colour);
    if (v.n() == 3) {
        QString c = QStringLiteral("#");
        for (int k = 0; k < 3; ++k) {
            const double x = v[k];
            if (!(x >= 0 && x <= 1))
                return false;
            c += QStringLiteral("%1").arg(int(std::lround(x * 255)), 2, 16, QLatin1Char('0')).toUpper();
        }
        colour = c;
        return true;
    }
    return false;
}

struct Style {
    QString colour;
    bool colourSet = false, lineSet = false;
    int dash = 0;
    QChar marker;
};

bool parseStyle(const QString &text, Style &st)
{
    if (colourByName(text, st.colour)) {
        st.colourSet = true;
        return true;
    }
    const QString s = text.trimmed();
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s[i];
        const QChar n = i + 1 < s.size() ? s[i + 1] : QChar();
        if (c == QLatin1Char('-') && n == QLatin1Char('-')) {
            st.dash = 1, st.lineSet = true, ++i;
        } else if (c == QLatin1Char('-') && n == QLatin1Char('.')) {
            st.dash = 3, st.lineSet = true, ++i;
        } else if (c == QLatin1Char('-')) {
            st.dash = 0, st.lineSet = true;
        } else if (c == QLatin1Char(':')) {
            st.dash = 2, st.lineSet = true;
        } else if (QStringLiteral("o.x*+s").contains(c)) {
            st.marker = c;
        } else if (QStringLiteral("d^v<>ph").contains(c)) {
            st.marker = QLatin1Char('o');
        } else if (QStringLiteral("rgbcmykw").contains(c)) {
            colourByName(QString(c), st.colour);
            st.colourSet = true;
        } else {
            return false;
        }
    }
    return !s.isEmpty();
}

bool isProperty(const Value &v)
{
    if (!v.isText())
        return false;
    static const QStringList names = {
        QStringLiteral("color"),           QStringLiteral("linewidth"),       QStringLiteral("linestyle"),
        QStringLiteral("marker"),          QStringLiteral("markersize"),      QStringLiteral("displayname"),
        QStringLiteral("markerfacecolor"), QStringLiteral("markeredgecolor"), QStringLiteral("facecolor"),
        QStringLiteral("edgecolor"),       QStringLiteral("barwidth"),
    };
    return names.contains(v.str().trimmed().toLower());
}

QString textOf(const Value &v)
{
    if (v.isText())
        return v.str();
    if (v.scalar())
        return plainNumber(v[0]);
    return mat2str(v, 5);
}

void release(Machine &m, Figure &f)
{
    for (const Series &s : f.series)
        m.budget.plotted -= s.x.size() + s.y.size();
}

QVector<double> toVector(const Value &v, qint64 from, qint64 count, qint64 stride)
{
    QVector<double> out;
    out.reserve(qsizetype(count));
    for (qint64 i = 0; i < count; ++i)
        out << v[from + i * stride];
    return out;
}

[[noreturn]] void needNumbers(const char *name)
{
    fail(QCoreApplication::translate("Program", "%1 needs numbers to draw, not text.").arg(QLatin1String(name)));
}

// One x/y pair, which may be several lines (a matrix: one per column).
std::vector<Series> pairUp(const Value &xIn, const Value &yIn, bool onlyY, const char *name)
{
    if (yIn.isText() || xIn.isText())
        needNumbers(name);
    std::vector<Series> out;
    const Value &y = yIn;
    if (onlyY) {
        if (y.vector()) {
            Series s;
            s.y = toVector(y, 0, y.n(), 1);
            for (qint64 i = 0; i < y.n(); ++i)
                s.x << double(i + 1);
            out.push_back(s);
        } else {
            for (qint64 j = 0; j < y.c; ++j) {
                Series s;
                s.y = toVector(y, j * y.r, y.r, 1);
                for (qint64 i = 0; i < y.r; ++i)
                    s.x << double(i + 1);
                out.push_back(s);
            }
        }
        return out;
    }
    const Value &x = xIn;
    if (x.vector() && y.vector()) {
        if (x.n() != y.n())
            fail(QCoreApplication::translate("Program", "%1 needs x and y of the same length, but they have %2 and %3 numbers.")
                     .arg(QLatin1String(name))
                     .arg(x.n())
                     .arg(y.n()));
        Series s;
        s.x = toVector(x, 0, x.n(), 1);
        s.y = toVector(y, 0, y.n(), 1);
        out.push_back(s);
        return out;
    }
    if (x.vector() && x.n() == y.r) {
        for (qint64 j = 0; j < y.c; ++j) {
            Series s;
            s.x = toVector(x, 0, x.n(), 1);
            s.y = toVector(y, j * y.r, y.r, 1);
            out.push_back(s);
        }
        return out;
    }
    if (x.vector() && x.n() == y.c) {
        for (qint64 i = 0; i < y.r; ++i) {
            Series s;
            s.x = toVector(x, 0, x.n(), 1);
            s.y = toVector(y, i, y.c, y.r);
            out.push_back(s);
        }
        return out;
    }
    if (x.r == y.r && x.c == y.c) {
        for (qint64 j = 0; j < y.c; ++j) {
            Series s;
            s.x = toVector(x, j * x.r, x.r, 1);
            s.y = toVector(y, j * y.r, y.r, 1);
            out.push_back(s);
        }
        return out;
    }
    fail(QCoreApplication::translate("Program", "%1 can't pair up x (%2) with y (%3).")
             .arg(QLatin1String(name), sizeText(x), sizeText(y)));
}

void applyProperty(std::vector<Series> &lines, const QString &prop, const Value &v, const char *name)
{
    const QString p = prop.trimmed().toLower();
    if (p == QLatin1String("color") || p == QLatin1String("markerfacecolor") || p == QLatin1String("markeredgecolor")
        || p == QLatin1String("facecolor") || p == QLatin1String("edgecolor")) {
        QString colour;
        if (!colourFrom(v, colour))
            fail(QCoreApplication::translate("Program", "%1 doesn't know the colour %2. It knows red, green, blue, orange, purple, cyan, magenta, yellow and ink.")
                     .arg(QLatin1String(name), textOf(v)));
        for (Series &s : lines)
            s.colour = colour;
    } else if (p == QLatin1String("linestyle")) {
        Style st;
        if (!v.isText() || !parseStyle(v.str(), st) || !st.lineSet)
            fail(QCoreApplication::translate("Program", "%1 doesn't understand the style %2.").arg(QLatin1String(name), textOf(v)));
        for (Series &s : lines)
            s.dash = st.dash, s.line = true;
    } else if (p == QLatin1String("marker")) {
        Style st;
        const QString t = v.isText() ? v.str().trimmed().toLower() : QString();
        if (t == QLatin1String("none")) {
            for (Series &s : lines)
                s.marker = QChar();
        } else {
            if (!v.isText() || !parseStyle(t, st) || st.marker.isNull())
                fail(QCoreApplication::translate("Program", "%1 doesn't understand the style %2.").arg(QLatin1String(name), textOf(v)));
            for (Series &s : lines)
                s.marker = st.marker;
        }
    } else if (p == QLatin1String("displayname")) {
        for (Series &s : lines)
            s.label = textOf(v);
    }
    // LineWidth, MarkerSize, BarWidth: taken and left alone
}

}   // namespace

Figure &Eval::figure()
{
    if (m.current < 0 || m.current >= m.figures.size()) {
        if (m.figures.size() >= kMaxFigures)
            fail(QCoreApplication::translate("Program", "A program can draw at most 20 figures."));
        m.figures.append(Figure());
        m.autoDash.append(0);
        m.current = int(m.figures.size()) - 1;
    }
    return m.figures[m.current];
}

namespace {

void addLines(Eval &ev, std::vector<Series> &lines, const std::vector<bool> &styled)
{
    Machine &m = ev.m;
    Figure &f = ev.figure();
    if (!m.hold) {
        release(m, f);
        f = Figure();
        m.autoDash[m.current] = 0;
    }
    qint64 points = 0;
    for (const Series &s : lines)
        points += s.x.size() + s.y.size();
    if (f.series.size() + qsizetype(lines.size()) > kMaxSeries)
        fail(QCoreApplication::translate("Program", "A figure can hold at most 20 lines."));
    if (m.budget.live + m.budget.plotted + points > kMaxAll)
        fail(QCoreApplication::translate("Program", "That needs more numbers than a program may hold in all (50 million)."));
    for (size_t k = 0; k < lines.size(); ++k) {
        Series &s = lines[k];
        if (!styled[k] && s.colour.isEmpty() && s.line && !s.bars)
            s.dash = m.autoDash[m.current]++ % 4;
        f.series.append(s);
    }
    m.budget.plotted += points;
}

Outs bPlot(Eval &ev, Args &a, int)
{
    std::vector<Series> lines;
    std::vector<bool> styled;
    size_t i = 0;
    const size_t n = a.size();
    while (i < n) {
        if (a[i].isText()) {
            if (isProperty(a[i]) && i + 1 < n) {
                applyProperty(lines, a[i].str(), a[i + 1], "plot");
                i += 2;
                continue;
            }
            if (lines.empty())
                fail(QCoreApplication::translate("Program", "%1 needs numbers to draw, like plot(x, y).").arg(QStringLiteral("plot")));
            fail(QCoreApplication::translate("Program", "%1 doesn't understand the style %2.").arg(QStringLiteral("plot"), textOf(a[i])));
        }
        const Value &first = a[i++];
        std::vector<Series> group;
        if (i < n && !a[i].isText()) {
            group = pairUp(first, a[i], false, "plot");
            ++i;
        } else {
            group = pairUp(first, first, true, "plot");
        }
        bool hasStyle = false;
        if (i < n && a[i].isText() && !isProperty(a[i])) {
            Style st;
            if (!parseStyle(a[i].str(), st))
                fail(QCoreApplication::translate("Program", "%1 doesn't understand the style %2.").arg(QStringLiteral("plot"), textOf(a[i])));
            for (Series &s : group) {
                if (st.colourSet)
                    s.colour = st.colour;
                s.dash = st.dash;
                s.marker = st.marker;
                s.line = st.lineSet || st.marker.isNull();
            }
            hasStyle = st.lineSet;
            ++i;
        }
        for (Series &s : group) {
            lines.push_back(s);
            styled.push_back(hasStyle);
        }
    }
    if (lines.empty())
        fail(QCoreApplication::translate("Program", "%1 needs numbers to draw, like plot(x, y).").arg(QStringLiteral("plot")));
    addLines(ev, lines, styled);
    return {};
}

Outs bScatter(Eval &ev, Args &a, int)
{
    if (a.size() < 2 || a[0].isText() || a[1].isText())
        fail(QCoreApplication::translate("Program", "%1 needs numbers to draw, like plot(x, y).").arg(QStringLiteral("scatter")));
    std::vector<Series> lines = pairUp(a[0], a[1], false, "scatter");
    for (Series &s : lines) {
        s.line = false;
        s.marker = QLatin1Char('o');
    }
    for (size_t i = 2; i < a.size(); ++i) {
        if (isProperty(a[i]) && i + 1 < a.size()) {
            applyProperty(lines, a[i].str(), a[i + 1], "scatter");
            ++i;
            continue;
        }
        QString colour;
        if (a[i].isText() && a[i].str().trimmed().toLower() == QLatin1String("filled"))
            continue;
        if ((a[i].isText() || a[i].n() == 3) && colourFrom(a[i], colour)) {
            for (Series &s : lines)
                s.colour = colour;
            continue;
        }
        Style st;
        if (a[i].isText() && parseStyle(a[i].str(), st)) {
            for (Series &s : lines) {
                if (st.colourSet)
                    s.colour = st.colour;
                if (!st.marker.isNull())
                    s.marker = st.marker;
            }
            continue;
        }
        if (a[i].isText())
            fail(QCoreApplication::translate("Program", "%1 doesn't understand the style %2.").arg(QStringLiteral("scatter"), textOf(a[i])));
        // sizes of the dots: taken and left alone
    }
    addLines(ev, lines, std::vector<bool>(lines.size(), true));
    return {};
}

Outs bBar(Eval &ev, Args &a, int)
{
    if (a.empty() || a[0].isText())
        fail(QCoreApplication::translate("Program", "%1 needs numbers to draw, like plot(x, y).").arg(QStringLiteral("bar")));
    size_t i = 1;
    std::vector<Series> lines;
    if (a.size() > 1 && !a[1].isText() && a[1].n() == a[0].n()) {
        lines = pairUp(a[0], a[1], false, "bar");
        i = 2;
    } else if (a.size() > 1 && !a[1].isText() && !a[0].vector()) {
        lines = pairUp(a[0], a[1], false, "bar");
        i = 2;
    } else {
        lines = pairUp(a[0], a[0], true, "bar");
    }
    for (Series &s : lines) {
        s.bars = true;
        s.line = false;
    }
    for (; i < a.size(); ++i) {
        if (isProperty(a[i]) && i + 1 < a.size()) {
            applyProperty(lines, a[i].str(), a[i + 1], "bar");
            ++i;
            continue;
        }
        QString colour;
        if (a[i].isText()) {
            if (!colourFrom(a[i], colour))
                fail(QCoreApplication::translate("Program", "%1 doesn't understand the style %2.").arg(QStringLiteral("bar"), textOf(a[i])));
            for (Series &s : lines)
                s.colour = colour;
        }
        // a bar width: taken and left alone
    }
    addLines(ev, lines, std::vector<bool>(lines.size(), true));
    return {};
}

Outs bTitle(Eval &ev, Args &a, int)
{
    ev.figure().title = textOf(a[0]);
    return {};
}

Outs bXlabel(Eval &ev, Args &a, int)
{
    ev.figure().xLabel = textOf(a[0]);
    return {};
}

Outs bYlabel(Eval &ev, Args &a, int)
{
    ev.figure().yLabel = textOf(a[0]);
    return {};
}

Outs bLegend(Eval &ev, Args &a, int)
{
    Figure &f = ev.figure();
    if (a.size() == 1 && a[0].isText()) {
        const QString w = a[0].str().trimmed().toLower();
        if (w == QLatin1String("off") || w == QLatin1String("hide")) {
            f.legend = false;
            return {};
        }
        if (w == QLatin1String("on") || w == QLatin1String("show")) {
            f.legend = true;
            return {};
        }
    }
    int k = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].isText() && a[i].str().trimmed().toLower() == QLatin1String("location")) {
            ++i;   // where the box goes: left to the window
            continue;
        }
        if (k < f.series.size())
            f.series[k].label = textOf(a[i]);
        ++k;
    }
    f.legend = true;
    return {};
}

Outs bHold(Eval &ev, Args &a, int)
{
    if (a.empty()) {
        ev.m.hold = !ev.m.hold;
        return {};
    }
    const QString w = a[0].isText() ? a[0].str().trimmed().toLower() : QString();
    if (w == QLatin1String("on") || w == QLatin1String("all"))
        ev.m.hold = true;
    else if (w == QLatin1String("off"))
        ev.m.hold = false;
    else
        fail(QCoreApplication::translate("Program", "hold can be on or off."));
    return {};
}

Outs bFigure(Eval &ev, Args &a, int)
{
    Machine &m = ev.m;
    if (!a.empty() && !a[0].isText() && !a[0].empty()) {
        const double k = a[0][0];
        if (k >= 1 && k == std::floor(k) && k <= m.figures.size()) {
            m.current = int(k) - 1;
            return {};
        }
    }
    m.current = -1;   // a new one
    m.hold = false;
    ev.figure();
    return {};
}

Outs bClose(Eval &ev, Args &a, int)
{
    Machine &m = ev.m;
    if (!a.empty() && a[0].isText() && a[0].str().trimmed().toLower() == QLatin1String("all")) {
        for (Figure &f : m.figures)
            release(m, f);
        m.figures.clear();
        m.autoDash.clear();
        m.current = -1;
        m.hold = false;
        return {};
    }
    int which = m.current;
    if (!a.empty() && !a[0].isText() && !a[0].empty())
        which = int(a[0][0]) - 1;
    if (which >= 0 && which < m.figures.size()) {
        release(m, m.figures[which]);
        m.figures.removeAt(which);
        m.autoDash.removeAt(which);
    }
    m.current = int(m.figures.size()) - 1;
    m.hold = false;
    return {};
}

Outs bClf(Eval &ev, Args &, int)
{
    Machine &m = ev.m;
    if (m.current >= 0 && m.current < m.figures.size()) {
        release(m, m.figures[m.current]);
        m.figures[m.current] = Figure();
        m.autoDash[m.current] = 0;
    }
    return {};
}

Outs bNothing(Eval &, Args &, int) { return {}; }   // grid, axis: the LCD keeps its own

}   // namespace

const Builtin kFigureBuiltins[] = {
    {"plot", 1, -1, bPlot},     {"scatter", 2, -1, bScatter}, {"bar", 1, -1, bBar},       {"title", 1, -1, bTitle},
    {"xlabel", 1, -1, bXlabel}, {"ylabel", 1, -1, bYlabel},   {"legend", 0, -1, bLegend}, {"hold", 0, 1, bHold},
    {"figure", 0, -1, bFigure}, {"close", 0, 1, bClose},      {"clf", 0, 0, bClf},        {"grid", 0, -1, bNothing},
    {"axis", 0, -1, bNothing},
};
const int kFigureBuiltinCount = int(sizeof kFigureBuiltins / sizeof kFigureBuiltins[0]);

} // namespace calclang
