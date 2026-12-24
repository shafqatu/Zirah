// How numbers look: x = 0.3333, aligned rows of a matrix, the short previews
// on the variable chips, and printf/sprintf/num2str/mat2str.
#include "internal.h"

#include <cstdio>

namespace calclang {

static QString special(double x)
{
    if (std::isnan(x))
        return QStringLiteral("NaN");
    return x < 0 ? QStringLiteral("-Inf") : QStringLiteral("Inf");
}

static void dropMinusZero(QString &s)
{
    if (!s.startsWith(QLatin1Char('-')))
        return;
    for (qsizetype i = 1; i < s.size(); ++i) {
        const QChar c = s[i];
        if (c == QLatin1Char('e'))
            break;
        if (c != QLatin1Char('0') && c != QLatin1Char('.'))
            return;
    }
    s.remove(0, 1);
}

// Every number of v in one common style (column-major order).
static QStringList cells(const Value &v, bool longFormat)
{
    const qint64 n = v.n();
    const double *d = v.p();
    bool allInt = true, anyFinite = false;
    double maxAbs = 0;
    for (qint64 i = 0; i < n; ++i) {
        const double x = d[i];
        if (!std::isfinite(x))
            continue;
        anyFinite = true;
        maxAbs = std::max(maxAbs, std::abs(x));
        if (x != std::floor(x))
            allInt = false;
    }
    enum { Int, Fixed, Exp } mode = Int;
    int decimals = 0;
    if (anyFinite && !(allInt && maxAbs < 1e15)) {
        if (maxAbs >= 1e5 || maxAbs < 1e-3) {
            mode = Exp;
            decimals = longFormat ? 15 : 4;
        } else {
            mode = Fixed;
            const int before = maxAbs < 1 ? 1 : int(std::floor(std::log10(maxAbs))) + 1;
            decimals = std::max(1, (longFormat ? 16 : 5) - before);
        }
    }
    QStringList out;
    out.reserve(qsizetype(n));
    for (qint64 i = 0; i < n; ++i) {
        const double x = d[i];
        if (!std::isfinite(x))
            out << special(x);
        else if (mode == Int)
            out << QString::number(x, 'f', 0);
        else if (mode == Fixed)
            out << QString::number(x, 'f', decimals);
        else
            out << QString::number(x, 'e', decimals);
    }
    if (mode != Int) {
        // the same number of decimals for all, no more than needed
        int strip = decimals;
        for (qint64 i = 0; i < n && strip > 0; ++i) {
            if (!std::isfinite(d[i]))
                continue;
            const QString &s = out[qsizetype(i)];
            qsizetype end = mode == Exp ? s.indexOf(QLatin1Char('e')) : s.size();
            int zeros = 0;
            while (zeros < decimals && s[end - 1 - zeros] == QLatin1Char('0'))
                ++zeros;
            strip = std::min(strip, zeros);
        }
        if (strip > 0) {
            for (qint64 i = 0; i < n; ++i) {
                if (!std::isfinite(d[i]))
                    continue;
                QString &s = out[qsizetype(i)];
                const qsizetype end = mode == Exp ? s.indexOf(QLatin1Char('e')) : s.size();
                const int cut = strip == decimals ? strip + 1 : strip;   // and the point
                s.remove(end - cut, cut);
            }
        }
    }
    for (QString &s : out)
        dropMinusZero(s);
    return out;
}

QString scalarText(double x, bool longFormat)
{
    return cells(Value::num(x), longFormat).value(0);
}

QStringList matrixRows(const Value &v, bool longFormat)
{
    QStringList rows;
    if (v.isText()) {
        for (int i = 0; i < v.r; ++i)
            rows << v.rowText(i);
        return rows;
    }
    const QStringList all = cells(v, longFormat);
    int width = 0;
    for (const QString &s : all)
        width = std::max(width, int(s.size()) - (s.startsWith(QLatin1Char('-')) ? 1 : 0));
    const int field = width + 4;
    const int perChunk = std::max(1, 80 / field);
    for (int c0 = 0; c0 < v.c; c0 += perChunk) {
        const int c1 = std::min(v.c, c0 + perChunk);
        if (v.c > perChunk) {
            if (c1 - c0 == 1)
                rows << QCoreApplication::translate("Program", " Column %1:").arg(c0 + 1);
            else
                rows << QCoreApplication::translate("Program", " Columns %1 to %2:").arg(c0 + 1).arg(c1);
        }
        for (int i = 0; i < v.r; ++i) {
            QString line;
            for (int j = c0; j < c1; ++j)
                line += all[qsizetype(i + qint64(j) * v.r)].rightJustified(field);
            rows << line;
        }
    }
    return rows;
}

QString shortNumber(double x)
{
    if (!std::isfinite(x))
        return special(x);
    QString s;
    if (x == std::floor(x) && std::abs(x) < 1e6) {
        s = QString::number(x, 'f', 0);
    } else if (std::abs(x) >= 0.01 && std::abs(x) < 1e6) {
        s = QString::number(std::round(x * 100) / 100, 'f', 2);
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    } else {
        s = QString::number(x, 'g', 3);
    }
    dropMinusZero(s);
    return s;
}

QString plainNumber(double x)
{
    if (!std::isfinite(x))
        return special(x);
    QString s = QString::number(x, 'g', 10);
    dropMinusZero(s);
    return s;
}

QString preview(const Value &v)
{
    if (v.isText()) {
        QString s = v.r > 1 ? v.rowText(0) + QStringLiteral("…") : v.str();
        s.replace(QLatin1Char('\n'), QLatin1Char(' '));
        if (s.size() > 16)
            s = s.left(15) + QStringLiteral("…");
        return QLatin1Char('"') + s + QLatin1Char('"');
    }
    if (v.empty())
        return QStringLiteral("[]");
    if (v.scalar())
        return shortNumber(v[0]);
    if (v.n() <= 12) {
        QStringList rows;
        for (int i = 0; i < v.r; ++i) {
            QStringList row;
            for (int j = 0; j < v.c; ++j)
                row << shortNumber(v.at(i, j));
            rows << row.join(QLatin1Char(' '));
        }
        const QString s = QLatin1Char('[') + rows.join(QStringLiteral("; ")) + QLatin1Char(']');
        if (s.size() <= 18)
            return s;
    }
    double lo = INFINITY, hi = -INFINITY;
    for (qint64 i = 0; i < v.n(); ++i) {
        const double x = v[i];
        if (std::isnan(x))
            continue;
        lo = std::min(lo, x);
        hi = std::max(hi, x);
    }
    if (lo > hi)
        return QStringLiteral("NaN");
    return shortNumber(lo) + QStringLiteral(" … ") + shortNumber(hi);
}

// ---- printf ----------------------------------------------------------------

static QString escapes(const QString &f)
{
    QString out;
    out.reserve(f.size());
    for (qsizetype i = 0; i < f.size(); ++i) {
        const QChar c = f[i];
        if (c != QLatin1Char('\\') || i + 1 >= f.size()) {
            out += c;
            continue;
        }
        const QChar n = f[++i];
        switch (n.unicode()) {
        case 'n': out += QLatin1Char('\n'); break;
        case 't': out += QLatin1Char('\t'); break;
        case 'r': out += QLatin1Char('\r'); break;
        case 'a': out += QChar(7); break;
        case '\\': out += QLatin1Char('\\'); break;
        case '"': out += QLatin1Char('"'); break;
        case '\'': out += QLatin1Char('\''); break;
        default: out += QLatin1Char('\\'); out += n; break;
        }
    }
    return out;
}

namespace {
struct Atom {
    bool isText = false;
    QString text;
    double x = 0;
};
struct Piece {
    QString literal;      // when conv is 0
    QChar conv;
    QString flags;
    int width = -1, precision = -1;
    bool starWidth = false, starPrecision = false;
};

QString padded(const QString &s, const Piece &p)
{
    if (p.width <= s.size())
        return s;
    if (p.flags.contains(QLatin1Char('-')))
        return s.leftJustified(p.width);
    return s.rightJustified(p.width);
}

template <class V>
QString cFormat(const Piece &p, const char *length, char conv, V value)
{
    QByteArray spec = "%";
    spec += p.flags.toLatin1();
    if (p.width >= 0)
        spec += QByteArray::number(p.width);
    if (p.precision >= 0)
        spec += '.' + QByteArray::number(p.precision);
    spec += length;
    spec += conv;
    char buf[512];
    const int n = std::snprintf(buf, sizeof buf, spec.constData(), value);
    if (n < 0)
        return {};
    if (n < int(sizeof buf))
        return QString::fromLatin1(buf, n);
    QByteArray big(n + 1, '\0');
    std::snprintf(big.data(), size_t(n) + 1, spec.constData(), value);
    return QString::fromLatin1(big.constData(), n);
}

QString formatAtom(const Piece &p, const Atom &a)
{
    const char conv = char(p.conv.unicode());
    if (a.isText) {   // text goes in as it is, whatever the conversion
        QString s = a.text;
        if (conv == 's' && p.precision >= 0)
            s = s.left(p.precision);
        return padded(s, p);
    }
    const double x = a.x;
    if (!std::isfinite(x)) {
        Piece q = p;
        q.precision = -1;
        return padded(special(x), q);
    }
    switch (conv) {
    case 'd':
    case 'i':
    case 'u':
        if (x == std::floor(x) && std::abs(x) < 9.2e18)
            return cFormat(p, "ll", 'd', (long long)x);
        return cFormat(p, "", p.precision >= 0 ? 'f' : 'g', x);
    case 'x':
    case 'X':
    case 'o':
        if (x == std::floor(x) && x >= 0 && x < 1.8e19)
            return cFormat(p, "ll", conv, (unsigned long long)x);
        return cFormat(p, "", 'g', x);
    case 'c':
        if (x >= 0 && x <= 0x10FFFF && x == std::floor(x)) {
            const char32_t ch = char32_t(x);
            return padded(QString::fromUcs4(&ch, 1), p);
        }
        return padded(plainNumber(x), p);
    case 's': {
        QString s = QString::number(x, 'g', p.precision >= 0 ? std::max(1, p.precision) : 15);
        Piece q = p;
        q.precision = -1;
        return padded(s, q);
    }
    default:
        return cFormat(p, "", conv, x);
    }
}

std::vector<Piece> pieces(const QString &f)
{
    std::vector<Piece> out;
    QString lit;
    for (qsizetype i = 0; i < f.size(); ++i) {
        if (f[i] != QLatin1Char('%')) {
            lit += f[i];
            continue;
        }
        if (i + 1 < f.size() && f[i + 1] == QLatin1Char('%')) {
            lit += QLatin1Char('%');
            ++i;
            continue;
        }
        qsizetype k = i + 1;
        Piece p;
        while (k < f.size() && QStringLiteral("-+ #0").contains(f[k]))
            p.flags += f[k++];
        if (k < f.size() && f[k] == QLatin1Char('*')) {
            p.starWidth = true;
            ++k;
        } else {
            int w = 0;
            bool any = false;
            while (k < f.size() && f[k].isDigit()) {
                w = std::min(w * 10 + f[k++].digitValue(), 400);
                any = true;
            }
            if (any)
                p.width = w;
        }
        if (k < f.size() && f[k] == QLatin1Char('.')) {
            ++k;
            if (k < f.size() && f[k] == QLatin1Char('*')) {
                p.starPrecision = true;
                ++k;
            } else {
                int pr = 0;
                while (k < f.size() && f[k].isDigit())
                    pr = std::min(pr * 10 + f[k++].digitValue(), 300);
                p.precision = pr;
            }
        }
        while (k < f.size() && QStringLiteral("lhLqjzt").contains(f[k]))
            ++k;
        if (k < f.size() && QStringLiteral("diouxXfFeEgGcs").contains(f[k])) {
            if (!lit.isEmpty()) {
                Piece l;
                l.literal = lit;
                out.push_back(l);
                lit.clear();
            }
            p.conv = f[k];
            out.push_back(p);
            i = k;
        } else {
            lit += f.mid(i, k - i + (k < f.size() ? 1 : 0));
            i = k;
        }
    }
    if (!lit.isEmpty()) {
        Piece l;
        l.literal = lit;
        out.push_back(l);
    }
    return out;
}
} // namespace

QString formatText(const QString &format, const Args &args, size_t from)
{
    const std::vector<Piece> ps = pieces(escapes(format));
    std::vector<Atom> atoms;
    for (size_t k = from; k < args.size(); ++k) {
        const Value &v = args[k];
        if (v.isText()) {
            Atom a;
            a.isText = true;
            a.text = v.str();
            atoms.push_back(a);
        } else {
            for (qint64 i = 0; i < v.n(); ++i) {
                Atom a;
                a.x = v[i];
                atoms.push_back(a);
            }
        }
    }
    bool anySpec = false;
    for (const Piece &p : ps)
        anySpec = anySpec || !p.conv.isNull();
    QString out;
    size_t next = 0;
    auto take = [&](int &into) {
        if (next < atoms.size() && !atoms[next].isText) {
            into = int(std::clamp(atoms[next].x, 0.0, 400.0));
            ++next;
            return true;
        }
        return false;
    };
    for (;;) {
        for (const Piece &piece : ps) {
            if (piece.conv.isNull()) {
                out += piece.literal;
                continue;
            }
            Piece p = piece;
            if (p.starWidth && !take(p.width) && !atoms.empty())
                return out;
            if (p.starPrecision && !take(p.precision) && !atoms.empty())
                return out;
            if (next >= atoms.size()) {
                if (!atoms.empty())
                    return out;
                continue;   // no values at all: the specs print nothing
            }
            out += formatAtom(p, atoms[next++]);
            if (out.size() > 1000000)
                return out;
        }
        if (!anySpec || next >= atoms.size())
            return out;
    }
}

QString num2str(const Value &v, const Args &args)
{
    if (v.isText())
        return v.str();
    if (args.size() > 1 && args[1].isText())
        return formatText(args[1].str(), {v}, 0);
    int precision = 0;
    if (args.size() > 1 && !args[1].empty())
        precision = std::clamp(int(args[1][0]), 1, 17);
    auto one = [&](double x) -> QString {
        if (!std::isfinite(x))
            return special(x);
        QString s;
        if (precision)
            s = QString::number(x, 'g', precision);
        else if (x == std::floor(x) && std::abs(x) < 1e15)
            s = QString::number(x, 'f', 0);
        else {
            const int digits = std::clamp(int(std::floor(std::log10(std::max(std::abs(x), 1e-300)))) + 5, 5, 16);
            s = QString::number(x, 'g', digits);
        }
        dropMinusZero(s);
        return s;
    };
    QStringList rows;
    for (int i = 0; i < v.r; ++i) {
        QStringList row;
        for (int j = 0; j < v.c; ++j)
            row << one(v.at(i, j));
        rows << row.join(QStringLiteral("  "));
    }
    return rows.join(QLatin1Char('\n'));
}

QString mat2str(const Value &v, int precision)
{
    if (v.isText())
        return QLatin1Char('"') + v.str() + QLatin1Char('"');
    auto one = [&](double x) -> QString {
        if (v.isBool())
            return x ? QStringLiteral("true") : QStringLiteral("false");
        if (!std::isfinite(x))
            return special(x);
        QString s = QString::number(x, 'g', precision);
        dropMinusZero(s);
        return s;
    };
    if (v.scalar())
        return one(v[0]);
    QStringList rows;
    for (int i = 0; i < v.r; ++i) {
        QStringList row;
        for (int j = 0; j < v.c; ++j)
            row << one(v.at(i, j));
        rows << row.join(QLatin1Char(' '));
    }
    return QLatin1Char('[') + rows.join(QLatin1Char(';')) + QLatin1Char(']');
}

} // namespace calclang
