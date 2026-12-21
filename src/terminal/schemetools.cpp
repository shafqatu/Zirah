// SPDX-License-Identifier: GPL-3.0-or-later
#include "schemetools.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

namespace
{
constexpr qint64 kMostSchemeBytes = 1024 * 1024;
constexpr qint64 kMostPictureBytes = 60LL * 1024 * 1024;
constexpr qint64 kMostPixels = 100'000'000;
constexpr qint64 kMostPagePixels = 36'000'000;   // an 8K screen is 33 million
constexpr int kMostPageSide = 8192;
constexpr double kReads = 4.5;                    // WCAG AA, for ordinary text
constexpr int kStrips = 40;
const char kStatsKey[] = "ZirahBackground";

QString localPath(const QString &path)
{
    return path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path;
}

// ---- Colour arithmetic ----------------------------------------------------------------

// sRGB to linear light, worked out once for every byte value
const std::array<double, 256> &linear()
{
    static const std::array<double, 256> table = [] {
        std::array<double, 256> t{};
        for (int i = 0; i < 256; ++i) {
            const double c = i / 255.0;
            t[i] = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        }
        return t;
    }();
    return table;
}

inline double luminance(QRgb c)
{
    const auto &t = linear();
    return 0.2126 * t[qRed(c)] + 0.7152 * t[qGreen(c)] + 0.0722 * t[qBlue(c)];
}
double luminance(const QColor &c) { return luminance(c.rgb()); }
inline double ratio(double a, double b) { return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05); }
double contrastOf(const QColor &a, const QColor &b) { return ratio(luminance(a), luminance(b)); }

// White reads better on it than black (the two are level near 0.179)
bool isDark(const QColor &c)
{
    const double l = luminance(c);
    return (l + 0.05) * (l + 0.05) <= 1.05 * 0.05;
}

QColor opaque(const QColor &c)
{
    const QColor rgb = c.toRgb();
    return QColor(rgb.red(), rgb.green(), rgb.blue());
}
QString upperHex(const QColor &c) { return opaque(c).name(QColor::HexRgb).toUpper(); }
QString lowerHex(const QColor &c) { return opaque(c).name(QColor::HexRgb); }

QColor mix(const QColor &a, const QColor &b, double t)
{
    const QColor x = opaque(a), y = opaque(b);
    const auto m = [t](int p, int q) { return qBound(0, qRound(p + (q - p) * t), 255); };
    return QColor(m(x.red(), y.red()), m(x.green(), y.green()), m(x.blue(), y.blue()));
}

// A colour with alpha (#AARRGGBB, as Looks.js has some) as it looks over the page
QColor over(const QColor &c, const QColor &page) { return c.alpha() == 255 ? opaque(c) : mix(page, c, c.alphaF()); }

struct Hsl
{
    double h, s, l;   // h in degrees, -1 for greys
};
Hsl hslOf(const QColor &c)
{
    float h, s, l;
    c.toHsl().getHslF(&h, &s, &l);
    return {h < 0 ? -1.0 : h * 360.0, s, l};
}
QColor fromHsl(double h, double s, double l)
{
    const double hue = h < 0 ? 0 : std::fmod(h, 360.0) / 360.0;
    return opaque(QColor::fromHslF(float(hue), float(h < 0 ? 0 : qBound(0.0, s, 1.0)), float(qBound(0.0, l, 1.0))));
}
// How colourful, 0 (grey) to 1, whatever the lightness
double chroma(const QColor &c)
{
    const QColor x = opaque(c);
    return (std::max({x.red(), x.green(), x.blue()}) - std::min({x.red(), x.green(), x.blue()})) / 255.0;
}
double hueDistance(double a, double b) { return std::fabs(std::fmod(a - b + 540.0, 360.0) - 180.0); }

QColor lighterOf(const QColor &c)
{
    const Hsl x = hslOf(c);
    return fromHsl(x.h, x.s, x.l + (1 - x.l) * 0.3);
}
QColor darkerOf(const QColor &c)
{
    const Hsl x = hslOf(c);
    return fromHsl(x.h, x.s, x.l * 0.75);
}

// Only the lightness moves (lighter on a dark page, darker on a light one),
// so a red stays that red. Tested on the 8-bit colour that will be drawn, so
// rounding can't take it back under the target
QColor fixColour(const QColor &c, const QColor &bg, double target)
{
    const QColor from = opaque(c), page = opaque(bg);
    if (contrastOf(from, page) >= target) return from;
    const bool up = isDark(page);
    const double pageLum = luminance(page);
    const Hsl x = hslOf(from);
    const auto at = [&](double l) { return fromHsl(x.h, x.s, l); };
    const auto reads = [&](const QColor &q) {
        const double l = luminance(q);
        return (up ? l >= pageLum : l <= pageLum) && ratio(l, pageLum) >= target;
    };
    double lo = x.l, hi = up ? 1.0 : 0.0;
    if (!reads(at(hi))) return at(hi);   // as far as it goes
    for (int i = 0; i < 30; ++i) {
        const double mid = (lo + hi) / 2;
        (reads(at(mid)) ? hi : lo) = mid;
    }
    return at(hi);
}

// "#rrggbb", "rrggbb", "0xrrggbb", "#rgb", X11's "rgb:r/g/b" and colour names
QColor parseColour(QString v)
{
    v = v.trimmed();
    if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front()) v = v.mid(1, v.size() - 2).trimmed();
    if (v.isEmpty()) return {};
    static const QRegularExpression hex6(QStringLiteral("^(?:#|0x)?([0-9a-f]{6})(?:[0-9a-f]{2})?$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression hex3(QStringLiteral("^#([0-9a-f])([0-9a-f])([0-9a-f])$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression x11(QStringLiteral("^rgb:([0-9a-f]{1,4})/([0-9a-f]{1,4})/([0-9a-f]{1,4})$"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = hex6.match(v); m.hasMatch()) return QColor::fromString(QString(QLatin1Char('#') + m.captured(1)));
    if (const auto m = hex3.match(v); m.hasMatch()) {
        const auto byte = [&](int i) { return m.captured(i).toInt(nullptr, 16) * 17; };
        return QColor(byte(1), byte(2), byte(3));
    }
    if (const auto m = x11.match(v); m.hasMatch()) {
        // Each part is a fraction of its own width: "f" and "ffff" are both full
        const auto byte = [&](int i) {
            const QString p = m.captured(i);
            return qRound(p.toInt(nullptr, 16) * 255.0 / ((1 << (4 * p.size())) - 1));
        };
        return QColor(byte(1), byte(2), byte(3));
    }
    if (QColor::isValidColorName(v)) {
        const QColor c = QColor::fromString(v);
        if (c.alpha() == 255) return opaque(c);
    }
    return {};
}

// A name from a file: no control characters or hidden direction marks, one
// line, at most 40 characters
QString cleanName(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        const char16_t u = ch.unicode();
        if (u == '\t' || u == '\n' || u == '\r' || u == '\v' || u == '\f' || u == 0x2028 || u == 0x2029) out += QLatin1Char(' ');
        else if (ch.category() == QChar::Other_Control || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069)) continue;
        else out += ch;
    }
    out = out.simplified();
    if (out.size() > 40) {
        int n = 40;
        if (out.at(n - 1).isHighSurrogate()) --n;
        out = out.left(n).trimmed();
    }
    return out;
}

// ---- Schemes ---------------------------------------------------------------------------

struct Raw
{
    QString name;
    QColor bg, fg, cursor, selection;
    std::array<QColor, 16> palette;
};

bool put(QColor &slot, const QString &value)
{
    const QColor c = parseColour(value);
    if (!c.isValid()) return false;
    slot = c;
    return true;
}

// Zirah's own Vault Night and Paper (Looks.js), for what a file leaves out
struct Fallback
{
    const char *bg, *fg;
    std::array<const char *, 16> palette;
};
const Fallback kNight = {"#0E1621", "#D5DEE9",
                         {"#1A2433", "#F0736B", "#7FD18B", "#E6B450", "#6FA8F2", "#C792EA", "#5FD1D0", "#C3CDD9",
                          "#56677D", "#FF9A92", "#A3E6AC", "#F5CE7A", "#9CC4FF", "#DDB4F5", "#8BE6E4", "#F2F6FA"}};
const Fallback kDay = {"#FBF8F1", "#2C2A26",
                       {"#2C2A26", "#B3261E", "#2E7D32", "#8A6100", "#1F5FAD", "#8E3A9C", "#00727A", "#6B665C",
                        "#8A857A", "#D0362C", "#3C9A41", "#A67600", "#2F76CF", "#A64DB5", "#0A8A93", "#1A1916"}};

QVariantMap schemeMap(const Raw &s)
{
    QVariantList palette;
    for (const QColor &c : s.palette) palette << upperHex(c);
    return {{QStringLiteral("name"), s.name},
            {QStringLiteral("kind"), isDark(s.bg) ? QStringLiteral("dark") : QStringLiteral("light")},
            {QStringLiteral("bg"), upperHex(s.bg)},
            {QStringLiteral("fg"), upperHex(s.fg)},
            {QStringLiteral("cursor"), upperHex(s.cursor)},
            {QStringLiteral("selection"), upperHex(s.selection)},
            {QStringLiteral("selectionText"), QString()},
            {QStringLiteral("palette"), palette}};
}

// What a file left out, filled in: brights from their normal colour (lighter),
// the cursor from the text, the selection between page and text
QVariantMap finish(Raw raw, const QString &fileName)
{
    if (!raw.bg.isValid()) raw.bg = QColor::fromString(raw.fg.isValid() && !isDark(raw.fg) ? kNight.bg : raw.fg.isValid() ? kDay.bg : kNight.bg);
    const Fallback &usual = isDark(raw.bg) ? kNight : kDay;
    if (!raw.fg.isValid()) raw.fg = QColor::fromString(usual.fg);
    for (int i = 0; i < 8; ++i)
        if (!raw.palette[i].isValid()) raw.palette[i] = raw.palette[i + 8].isValid() ? darkerOf(raw.palette[i + 8]) : QColor::fromString(usual.palette[i]);
    for (int i = 8; i < 16; ++i)
        if (!raw.palette[i].isValid()) raw.palette[i] = lighterOf(raw.palette[i - 8]);
    if (!raw.cursor.isValid()) raw.cursor = raw.fg;
    if (!raw.selection.isValid()) raw.selection = mix(raw.bg, raw.fg, 0.25);
    raw.name = cleanName(raw.name);
    if (raw.name.isEmpty()) raw.name = cleanName(fileName);
    if (raw.name.isEmpty()) raw.name = QCoreApplication::translate("SchemeTools", "Colours from a file");
    return schemeMap(raw);
}

QColor colourOf(const QVariant &v)
{
    if (v.metaType().id() == QMetaType::QColor) return v.value<QColor>();
    return QColor::fromString(v.toString().trimmed());
}

QVariantList listOf(const QVariant &v)
{
    if (v.metaType() == QMetaType::fromType<QJSValue>()) return v.value<QJSValue>().toVariant().toList();
    return v.toList();
}

// A scheme from QML, checked and with every colour solid
bool fromMap(const QVariantMap &m, Raw &s, QString *why)
{
    s.bg = colourOf(m.value(QStringLiteral("bg")));
    s.fg = colourOf(m.value(QStringLiteral("fg")));
    if (!s.bg.isValid() || !s.fg.isValid()) {
        *why = QCoreApplication::translate("SchemeTools", "These colours have no page or text colour, so Zirah can’t save them.");
        return false;
    }
    s.bg = opaque(s.bg);
    s.fg = over(s.fg, s.bg);
    const QVariantList palette = listOf(m.value(QStringLiteral("palette")));
    for (int i = 0; i < 16; ++i) {
        const QColor c = i < palette.size() ? colourOf(palette.at(i)) : QColor();
        if (!c.isValid()) {
            *why = QCoreApplication::translate("SchemeTools", "These colours don’t have all 16 that programs use, so Zirah can’t save them.");
            return false;
        }
        s.palette[i] = over(c, s.bg);
    }
    const QColor cursor = colourOf(m.value(QStringLiteral("cursor")));
    const QColor selection = colourOf(m.value(QStringLiteral("selection")));
    s.cursor = cursor.isValid() ? over(cursor, s.bg) : s.fg;
    s.selection = selection.isValid() ? over(selection, s.bg) : mix(s.bg, s.fg, 0.25);
    s.name = cleanName(m.value(QStringLiteral("name")).toString());
    if (s.name.isEmpty()) s.name = QStringLiteral("Zirah");
    return true;
}

// ---- Just enough TOML and YAML ---------------------------------------------------------

// TOML for colour files: tables, dotted and quoted keys, strings, arrays and
// inline tables. Every value lands under its whole dotted path in lower case;
// arrays as string lists
class Toml
{
  public:
    static QHash<QString, QVariant> read(const QString &text)
    {
        Toml t(text);
        t.all();
        return t.m_out;
    }

  private:
    explicit Toml(const QString &text) : m_s(text) {}
    bool more() const { return m_i < m_s.size(); }
    QChar at() const { return more() ? m_s.at(m_i) : QChar(); }
    void blank(bool lines)
    {
        while (more()) {
            const QChar c = at();
            if (c == ' ' || c == '\t' || c == '\r' || (lines && c == '\n')) ++m_i;
            else if (c == '#') restOfLine();
            else break;
        }
    }
    void restOfLine()
    {
        while (more() && at() != '\n') ++m_i;
    }
    QString quoted()
    {
        const QChar q = at();
        ++m_i;
        // Three quotes: a string over several lines
        const bool tri = m_s.mid(m_i, 2) == QString(2, q);
        if (tri) m_i += 2;
        QString out;
        while (more()) {
            const QChar c = at();
            if (c == q && (!tri || m_s.mid(m_i, 3) == QString(3, q))) {
                m_i += tri ? 3 : 1;
                return out;
            }
            if (!tri && c == '\n') return out;   // an unfinished string ends with its line
            if (c == '\\' && q == '"' && m_i + 1 < m_s.size()) {
                const QChar e = m_s.at(++m_i);
                ++m_i;
                if (e == 'n') out += QLatin1Char('\n');
                else if (e == 't') out += QLatin1Char('\t');
                else if (e == 'u' || e == 'U') {
                    const int n = e == 'u' ? 4 : 8;
                    bool ok = false;
                    const char32_t code = m_s.mid(m_i, n).toUInt(&ok, 16);
                    if (ok && code <= 0x10FFFF) out += QString::fromUcs4(&code, 1);
                    m_i += n;
                } else out += e;
                continue;
            }
            out += c;
            ++m_i;
        }
        return out;
    }
    QString key()
    {
        QStringList parts;
        while (more()) {
            blank(false);
            const QChar c = at();
            if (c == '"' || c == '\'') parts << quoted();
            else {
                const qsizetype from = m_i;
                while (more() && (at().isLetterOrNumber() || at() == '_' || at() == '-')) ++m_i;
                if (m_i == from) break;
                parts << m_s.mid(from, m_i - from);
            }
            blank(false);
            if (at() != '.') break;
            ++m_i;
        }
        return parts.join(QLatin1Char('.'));
    }
    QVariant value(const QString &path, int depth)
    {
        if (depth > 8) {
            restOfLine();
            return {};
        }
        const QChar c = at();
        if (c == '"' || c == '\'') return quoted();
        if (c == '[') {
            ++m_i;
            QStringList list;
            while (more()) {
                blank(true);
                if (at() == ']') {
                    ++m_i;
                    break;
                }
                list << value(path, depth + 1).toString();
                blank(true);
                if (at() == ',') ++m_i;
                else {
                    if (at() == ']') ++m_i;
                    break;
                }
            }
            return list;
        }
        if (c == '{') {
            ++m_i;
            while (more()) {
                blank(false);
                if (at() == '}') {
                    ++m_i;
                    break;
                }
                const QString k = key();
                blank(false);
                if (k.isEmpty() || at() != '=') break;
                ++m_i;
                blank(false);
                const QString inner = path + QLatin1Char('.') + k;
                const QVariant v = value(inner, depth + 1);
                if (v.isValid()) m_out.insert(inner.toLower(), v);
                blank(false);
                if (at() == ',') ++m_i;
                else {
                    if (at() == '}') ++m_i;
                    break;
                }
            }
            return {};
        }
        // A bare word: a number, true or false, or 0x… as some files write colours
        const qsizetype from = m_i;
        while (more() && !QStringView(u",]}\n#").contains(at())) ++m_i;
        return m_s.mid(from, m_i - from).trimmed();
    }
    void all()
    {
        QString table;
        while (more()) {
            blank(true);
            if (!more()) break;
            if (at() == '[') {
                ++m_i;
                if (at() == '[') ++m_i;   // [[an array of tables]]: read as a plain table
                table = key().toLower();
                restOfLine();
                continue;
            }
            const QString k = key();
            blank(false);
            if (k.isEmpty() || at() != '=') {
                restOfLine();
                continue;
            }
            ++m_i;
            blank(false);
            const QString path = table.isEmpty() ? k : table + QLatin1Char('.') + k;
            const QVariant v = value(path, 0);
            if (v.isValid()) m_out.insert(path.toLower(), v);
            restOfLine();
        }
    }

    const QString m_s;
    qsizetype m_i = 0;
    QHash<QString, QVariant> m_out;
};

// YAML for base16 and Alacritty's older files: "key: value" lines nested by
// their indent, flattened to dotted lower-case paths
QHash<QString, QVariant> flatYaml(const QString &text)
{
    static const QRegularExpression colourStart(QStringLiteral("^#[0-9a-f]{3,8}\\b"), QRegularExpression::CaseInsensitiveOption);
    const auto unquote = [](const QString &raw) {
        const QString v = raw.trimmed();
        QString s;
        if (v.startsWith(QLatin1Char('"'))) {
            for (qsizetype i = 1; i < v.size(); ++i) {
                if (v[i] == '\\' && i + 1 < v.size()) s += v[++i];
                else if (v[i] == '"') break;
                else s += v[i];
            }
            return s;
        }
        if (v.startsWith(QLatin1Char('\''))) {
            for (qsizetype i = 1; i < v.size(); ++i) {
                if (v[i] == '\'') {
                    if (i + 1 < v.size() && v[i + 1] == '\'') {
                        s += QLatin1Char('\'');
                        ++i;
                        continue;
                    }
                    break;
                }
                s += v[i];
            }
            return s;
        }
        // " #" starts a comment; a colour may start with "#" itself
        if (v.startsWith(QLatin1Char('#')) && !colourStart.match(v).hasMatch()) return QString();
        const qsizetype hash = v.indexOf(QLatin1String(" #"));
        return (hash < 0 ? v : v.left(hash)).trimmed();
    };
    QHash<QString, QVariant> out;
    QList<QPair<int, QString>> parents;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const QString t = line.trimmed();
        if (t.isEmpty() || t.startsWith(QLatin1Char('#')) || t.startsWith(QLatin1Char('-'))) continue;
        int indent = 0;
        while (indent < line.size() && (line[indent] == ' ' || line[indent] == '\t')) ++indent;
        // The key ends at the first ':' followed by a space or the line's end
        qsizetype colon = -1, from = 0;
        if (t.startsWith(QLatin1Char('"')) || t.startsWith(QLatin1Char('\''))) from = qMax<qsizetype>(1, t.indexOf(t[0], 1));
        for (qsizetype i = from; i < t.size(); ++i)
            if (t[i] == ':' && (i + 1 == t.size() || t[i + 1] == ' ' || t[i + 1] == '\t')) {
                colon = i;
                break;
            }
        if (colon <= 0) continue;
        const QString key = unquote(t.left(colon)).toLower();
        const QString rest = t.mid(colon + 1).trimmed();
        const QString value = unquote(rest);
        while (!parents.isEmpty() && parents.last().first >= indent) parents.removeLast();
        QStringList path;
        for (const auto &p : parents) path << p.second;
        path << key;
        if (value.isEmpty() && !rest.startsWith(QLatin1Char('"')) && !rest.startsWith(QLatin1Char('\''))) parents.append({indent, key});
        else out.insert(path.join(QLatin1Char('.')), value);
    }
    return out;
}

// ---- Reading each format ---------------------------------------------------------------

const char *const kAnsiNames[8] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};
const char *const kWindowsNames[16] = {"black", "red", "green", "yellow", "blue", "purple", "cyan", "white",
                                       "brightBlack", "brightRed", "brightGreen", "brightYellow", "brightBlue", "brightPurple", "brightCyan", "brightWhite"};

// iTerm2: a property list of colours, each with "Red Component" and so on, 0..1
bool readIterm(const QByteArray &data, Raw &raw)
{
    static const QRegularExpression ansi(QStringLiteral("^Ansi (\\d{1,2}) Color$"));
    QXmlStreamReader x(data);
    int dicts = 0;
    QString outer, inner;
    double rgb[3] = {-1, -1, -1};
    bool any = false;
    while (!x.atEnd() && !x.hasError()) {
        x.readNext();
        if (x.isStartElement()) {
            const QStringView n = x.name();
            if (n == u"dict") {
                if (++dicts == 2) rgb[0] = rgb[1] = rgb[2] = -1;
            } else if (n == u"key") {
                const QString k = x.readElementText().trimmed();
                if (dicts == 1) outer = k;
                else if (dicts == 2) inner = k;
            } else if (dicts == 2 && (n == u"real" || n == u"integer")) {
                const double v = x.readElementText().trimmed().toDouble();
                if (inner == u"Red Component") rgb[0] = v;
                else if (inner == u"Green Component") rgb[1] = v;
                else if (inner == u"Blue Component") rgb[2] = v;
            }
        } else if (x.isEndElement() && x.name() == u"dict") {
            if (dicts == 2 && rgb[0] >= 0 && rgb[1] >= 0 && rgb[2] >= 0) {
                const auto byte = [](double v) { return qBound(0, qRound(v * 255), 255); };
                const QColor c(byte(rgb[0]), byte(rgb[1]), byte(rgb[2]));
                QColor *slot = nullptr;
                if (const auto m = ansi.match(outer); m.hasMatch() && m.captured(1).toInt() < 16) slot = &raw.palette[m.captured(1).toInt()];
                else if (outer == u"Background Color") slot = &raw.bg;
                else if (outer == u"Foreground Color") slot = &raw.fg;
                else if (outer == u"Cursor Color") slot = &raw.cursor;
                else if (outer == u"Selection Color") slot = &raw.selection;
                if (slot) {
                    *slot = c;
                    any = true;
                }
            }
            --dicts;
        }
    }
    return any;
}

// Windows Terminal's settings.json may have comments and commas before a
// closing bracket, which plain JSON doesn't allow
QByteArray plainJson(const QByteArray &in)
{
    QByteArray bare;
    bare.reserve(in.size());
    bool inString = false;
    for (qsizetype i = 0; i < in.size(); ++i) {
        const char c = in[i];
        if (inString) {
            bare += c;
            if (c == '\\' && i + 1 < in.size()) bare += in[++i];
            else if (c == '"') inString = false;
        } else if (c == '"') {
            inString = true;
            bare += c;
        } else if (c == '/' && i + 1 < in.size() && in[i + 1] == '/') {
            while (i < in.size() && in[i] != '\n') ++i;
            bare += '\n';
        } else if (c == '/' && i + 1 < in.size() && in[i + 1] == '*') {
            const qsizetype end = in.indexOf("*/", i + 2);
            i = end < 0 ? in.size() : end + 1;
            bare += ' ';
        } else bare += c;
    }
    QByteArray out;
    out.reserve(bare.size());
    inString = false;
    for (qsizetype i = 0; i < bare.size(); ++i) {
        const char c = bare[i];
        if (inString) {
            out += c;
            if (c == '\\' && i + 1 < bare.size()) out += bare[++i];
            else if (c == '"') inString = false;
            continue;
        }
        if (c == '"') inString = true;
        else if (c == ',') {
            qsizetype j = i + 1;
            while (j < bare.size() && std::isspace(uchar(bare[j]))) ++j;
            if (j < bare.size() && (bare[j] == '}' || bare[j] == ']')) continue;
        }
        out += c;
    }
    return out;
}

// One scheme object, or a whole settings.json whose first scheme is taken
bool readWindows(const QByteArray &data, Raw &raw)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(plainJson(data), &error);
    if (error.error != QJsonParseError::NoError) return false;
    const auto isScheme = [](const QJsonObject &o) { return o.contains(u"background") || o.contains(u"foreground") || o.contains(u"black"); };
    const auto firstOf = [&](const QJsonArray &list) {
        for (const QJsonValue &v : list)
            if (v.isObject() && isScheme(v.toObject())) return v.toObject();
        return QJsonObject();
    };
    QJsonObject scheme;
    if (doc.isArray()) scheme = firstOf(doc.array());
    else if (doc.object().value(u"schemes").isArray()) scheme = firstOf(doc.object().value(u"schemes").toArray());
    else if (isScheme(doc.object())) scheme = doc.object();
    if (scheme.isEmpty()) return false;
    bool any = false;
    const auto take = [&](QColor &slot, const QString &key) {
        if (put(slot, scheme.value(key).toString())) any = true;
    };
    for (int i = 0; i < 16; ++i) {
        take(raw.palette[i], QString::fromLatin1(kWindowsNames[i]));
        // Some tools say magenta where Windows Terminal says purple
        if (i % 8 == 5 && !raw.palette[i].isValid()) take(raw.palette[i], i < 8 ? QStringLiteral("magenta") : QStringLiteral("brightMagenta"));
    }
    take(raw.bg, QStringLiteral("background"));
    take(raw.fg, QStringLiteral("foreground"));
    take(raw.cursor, QStringLiteral("cursorColor"));
    take(raw.selection, QStringLiteral("selectionBackground"));
    raw.name = scheme.value(u"name").toString();
    return any;
}

// "color7" → 7, else -1
int colourNumber(const QString &key)
{
    if (!key.startsWith(QLatin1String("color"))) return -1;
    bool ok = false;
    const int n = key.mid(5).toInt(&ok);
    return ok && n >= 0 && n < 16 ? n : -1;
}

// Ghostty: "key = value", and "palette = 3=#rrggbb"
bool readGhostty(const QStringList &lines, Raw &raw)
{
    bool any = false;
    for (const QString &line : lines) {
        const QString t = line.trimmed();
        if (t.isEmpty() || t.startsWith(QLatin1Char('#'))) continue;
        const qsizetype eq = t.indexOf(QLatin1Char('='));
        if (eq < 0) continue;
        const QString key = t.left(eq).trimmed().toLower();
        const QString value = t.mid(eq + 1).trimmed();
        QColor *slot = nullptr;
        QString colour = value;
        if (key == u"palette") {
            const qsizetype eq2 = value.indexOf(QLatin1Char('='));
            bool ok = false;
            const int n = eq2 < 0 ? -1 : value.left(eq2).trimmed().toInt(&ok, 0);
            if (!ok || n < 0 || n > 15) continue;
            slot = &raw.palette[n];
            colour = value.mid(eq2 + 1);
        } else if (key == u"background") slot = &raw.bg;
        else if (key == u"foreground") slot = &raw.fg;
        else if (key == u"cursor-color") slot = &raw.cursor;
        else if (key == u"selection-background") slot = &raw.selection;
        if (slot && put(*slot, colour)) any = true;
    }
    return any;
}

// kitty: "key value", with the theme's name in a "## name:" line
bool readKitty(const QStringList &lines, Raw &raw)
{
    static const QRegularExpression named(QStringLiteral("^##\\s*name\\s*:\\s*(.+)$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression space(QStringLiteral("\\s+"));
    bool any = false;
    for (const QString &line : lines) {
        const QString t = line.trimmed();
        if (t.startsWith(QLatin1Char('#'))) {
            if (const auto m = named.match(t); m.hasMatch() && raw.name.isEmpty()) raw.name = m.captured(1);
            continue;
        }
        const QStringList parts = t.split(space, Qt::SkipEmptyParts);
        if (parts.size() < 2) continue;
        const QString key = parts[0].toLower();
        QColor *slot = nullptr;
        if (const int n = colourNumber(key); n >= 0) slot = &raw.palette[n];
        else if (key == u"background") slot = &raw.bg;
        else if (key == u"foreground") slot = &raw.fg;
        else if (key == u"cursor") slot = &raw.cursor;
        else if (key == u"selection_background") slot = &raw.selection;
        if (slot && put(*slot, parts[1])) any = true;
    }
    return any;
}

// Xresources: "*.color0: #rrggbb", "URxvt.background: …", with #define names
bool readXresources(const QStringList &lines, Raw &raw)
{
    static const QRegularExpression define(QStringLiteral("^#\\s*define\\s+(\\S+)\\s+(\\S+)"));
    static const QRegularExpression resource(QStringLiteral("^(?:[\\w\\-]*[*.])*(color\\d{1,3}|background|foreground|cursorcolor|highlightcolor)\\s*:\\s*(.*)$"),
                                             QRegularExpression::CaseInsensitiveOption);
    QHash<QString, QString> defines;
    bool any = false;
    for (const QString &line : lines) {
        const QString t = line.trimmed();
        if (t.isEmpty() || t.startsWith(QLatin1Char('!'))) continue;
        if (t.startsWith(QLatin1Char('#'))) {
            if (const auto m = define.match(t); m.hasMatch()) defines.insert(m.captured(1), m.captured(2));
            continue;
        }
        const auto m = resource.match(t);
        if (!m.hasMatch()) continue;
        const QString key = m.captured(1).toLower();
        QString value = m.captured(2).trimmed();
        if (defines.contains(value)) value = defines.value(value);
        QColor *slot = nullptr;
        if (const int n = colourNumber(key); n >= 0) slot = &raw.palette[n];
        else if (key == u"background") slot = &raw.bg;
        else if (key == u"foreground") slot = &raw.fg;
        else if (key == u"cursorcolor") slot = &raw.cursor;
        else if (key == u"highlightcolor") slot = &raw.selection;
        if (slot && put(*slot, value)) any = true;
    }
    return any;
}

// base16: base00..base0F, as base16-shell puts them on the ANSI colours. The
// newer files keep them under "palette:"
bool readBase16(const QHash<QString, QVariant> &y, Raw &raw)
{
    std::array<QColor, 16> base;
    int found = 0;
    for (int n = 0; n < 16; ++n) {
        const QString key = QStringLiteral("base0%1").arg(n, 0, 16);
        QString v = y.value(key).toString();
        if (v.isEmpty()) v = y.value(QStringLiteral("palette.") + key).toString();
        if (put(base[n], v)) ++found;
    }
    if (found < 8 || !base[0x0].isValid() || !base[0x5].isValid()) return false;
    static const int ansi[16] = {0x0, 0x8, 0xB, 0xA, 0xD, 0xE, 0xC, 0x5, 0x3, 0x8, 0xB, 0xA, 0xD, 0xE, 0xC, 0x7};
    for (int i = 0; i < 16; ++i) raw.palette[i] = base[ansi[i]];
    raw.bg = base[0x0];
    raw.fg = base[0x5];
    raw.cursor = base[0x5];
    raw.selection = base[0x2];
    raw.name = y.value(QStringLiteral("scheme")).toString();
    if (raw.name.isEmpty()) raw.name = y.value(QStringLiteral("name")).toString();
    return true;
}

bool isAlacritty(const QHash<QString, QVariant> &v)
{
    for (auto it = v.cbegin(); it != v.cend(); ++it)
        if (it.key().startsWith(u"colors.primary.") || it.key().startsWith(u"colors.normal.") || it.key().startsWith(u"colors.bright.")) return true;
    return false;
}

bool readAlacritty(const QHash<QString, QVariant> &v, Raw &raw)
{
    bool any = false;
    const auto take = [&](QColor &slot, const QString &key) {
        if (put(slot, v.value(key).toString())) any = true;
    };
    take(raw.bg, QStringLiteral("colors.primary.background"));
    take(raw.fg, QStringLiteral("colors.primary.foreground"));
    take(raw.cursor, QStringLiteral("colors.cursor.cursor"));
    take(raw.selection, QStringLiteral("colors.selection.background"));
    for (int i = 0; i < 8; ++i) {
        take(raw.palette[i], QStringLiteral("colors.normal.") + QLatin1String(kAnsiNames[i]));
        take(raw.palette[i + 8], QStringLiteral("colors.bright.") + QLatin1String(kAnsiNames[i]));
    }
    return any;
}

bool readWezTerm(const QHash<QString, QVariant> &v, Raw &raw)
{
    bool any = false;
    const auto take = [&](QColor &slot, const QString &value) {
        if (put(slot, value)) any = true;
    };
    take(raw.bg, v.value(QStringLiteral("colors.background")).toString());
    take(raw.fg, v.value(QStringLiteral("colors.foreground")).toString());
    take(raw.cursor, v.value(QStringLiteral("colors.cursor_bg")).toString());
    take(raw.selection, v.value(QStringLiteral("colors.selection_bg")).toString());
    const QStringList ansi = v.value(QStringLiteral("colors.ansi")).toStringList();
    const QStringList brights = v.value(QStringLiteral("colors.brights")).toStringList();
    for (int i = 0; i < 8; ++i) {
        if (i < ansi.size()) take(raw.palette[i], ansi[i]);
        if (i < brights.size()) take(raw.palette[i + 8], brights[i]);
    }
    raw.name = v.value(QStringLiteral("metadata.name")).toString();
    return any;
}

// Which format, from what's inside: the file's name may say nothing
QString readAny(const QByteArray &data, Raw &raw)
{
    QString text = QString::fromUtf8(data);
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QString start = text.trimmed();
    const QStringList lines = text.split(QLatin1Char('\n'));

    if (start.startsWith(QLatin1String("<?xml")) || start.startsWith(QLatin1String("<!DOCTYPE plist")) || start.startsWith(QLatin1String("<plist")))
        return readIterm(data, raw) ? QStringLiteral("iterm2") : QString();
    // JSON, once comments are gone: settings.json may start with one
    const QByteArray json = plainJson(data).trimmed();
    if ((json.startsWith('{') || json.startsWith('[')) && readWindows(data, raw)) return QStringLiteral("windows-terminal");

    using RE = QRegularExpression;
    static const RE base16(QStringLiteral("^\\s*base0[0-9a-f]\\s*:"), RE::MultilineOption | RE::CaseInsensitiveOption);
    static const RE tomlTable(QStringLiteral("^\\s*\\[\\s*(colors|metadata)\\b"), RE::MultilineOption);
    static const RE yamlColours(QStringLiteral("^colors\\s*:"), RE::MultilineOption);
    static const RE ghostty(QStringLiteral("^\\s*(palette\\s*=\\s*\\d+\\s*=|(background|foreground|cursor-color|selection-background)\\s*=)"), RE::MultilineOption);
    static const RE xresources(QStringLiteral("^\\s*(?:[\\w\\-]*[*.])+(color\\d{1,3}|background|foreground|cursorColor)\\s*:"), RE::MultilineOption | RE::CaseInsensitiveOption);
    static const RE kitty(QStringLiteral("^\\s*(color\\d{1,3}|background|foreground|cursor|selection_background)[ \\t]+[^\\s=:]"), RE::MultilineOption);

    if (base16.match(text).hasMatch() && readBase16(flatYaml(text), raw)) return QStringLiteral("base16");
    if (tomlTable.match(text).hasMatch()) {
        const QHash<QString, QVariant> toml = Toml::read(text);
        if (isAlacritty(toml)) {
            if (readAlacritty(toml, raw)) return QStringLiteral("alacritty");
        } else if (readWezTerm(toml, raw)) return QStringLiteral("wezterm");
    }
    if (yamlColours.match(text).hasMatch()) {
        const QHash<QString, QVariant> yaml = flatYaml(text);
        if (isAlacritty(yaml) && readAlacritty(yaml, raw)) return QStringLiteral("alacritty");
    }
    if (ghostty.match(text).hasMatch() && readGhostty(lines, raw)) return QStringLiteral("ghostty");
    if (xresources.match(text).hasMatch() && readXresources(lines, raw)) return QStringLiteral("xresources");
    if (kitty.match(text).hasMatch() && readKitty(lines, raw)) return QStringLiteral("kitty");
    return {};
}

// ---- Writing each format ---------------------------------------------------------------

QString tomlString(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('"'), QLatin1String("\\\""));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

QByteArray writeIterm(const Raw &s)
{
    QString out = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                 "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                                 "<plist version=\"1.0\">\n<dict>\n");
    const auto colour = [&out](const QString &key, const QColor &c) {
        const auto part = [](int v) { return QString::number(v / 255.0, 'g', 10); };
        out += QStringLiteral("\t<key>%1</key>\n\t<dict>\n"
                              "\t\t<key>Alpha Component</key>\n\t\t<real>1</real>\n"
                              "\t\t<key>Blue Component</key>\n\t\t<real>%2</real>\n"
                              "\t\t<key>Color Space</key>\n\t\t<string>sRGB</string>\n"
                              "\t\t<key>Green Component</key>\n\t\t<real>%3</real>\n"
                              "\t\t<key>Red Component</key>\n\t\t<real>%4</real>\n"
                              "\t</dict>\n")
                   .arg(key, part(c.blue()), part(c.green()), part(c.red()));
    };
    for (int i = 0; i < 16; ++i) colour(QStringLiteral("Ansi %1 Color").arg(i), s.palette[i]);
    colour(QStringLiteral("Background Color"), s.bg);
    colour(QStringLiteral("Bold Color"), s.fg);
    colour(QStringLiteral("Cursor Color"), s.cursor);
    colour(QStringLiteral("Cursor Text Color"), s.bg);
    colour(QStringLiteral("Foreground Color"), s.fg);
    // iTerm2 draws selected text black unless told: keep it the text's colour
    colour(QStringLiteral("Selected Text Color"), s.fg);
    colour(QStringLiteral("Selection Color"), s.selection);
    out += QLatin1String("</dict>\n</plist>\n");
    return out.toUtf8();
}

QByteArray writeGhostty(const Raw &s)
{
    QString out = QStringLiteral("# %1, from Zirah Terminal\n").arg(s.name);
    out += QStringLiteral("background = %1\nforeground = %2\ncursor-color = %3\ncursor-text = %4\nselection-background = %5\nselection-foreground = %6\n")
               .arg(lowerHex(s.bg), lowerHex(s.fg), lowerHex(s.cursor), lowerHex(s.bg), lowerHex(s.selection), lowerHex(s.fg));
    for (int i = 0; i < 16; ++i) out += QStringLiteral("palette = %1=%2\n").arg(i).arg(lowerHex(s.palette[i]));
    return out.toUtf8();
}

QByteArray writeWindows(const Raw &s)
{
    QJsonObject o;
    o.insert(u"name", s.name);
    o.insert(u"background", upperHex(s.bg));
    o.insert(u"foreground", upperHex(s.fg));
    o.insert(u"cursorColor", upperHex(s.cursor));
    o.insert(u"selectionBackground", upperHex(s.selection));
    for (int i = 0; i < 16; ++i) o.insert(QString::fromLatin1(kWindowsNames[i]), upperHex(s.palette[i]));
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

QByteArray writeKitty(const Raw &s)
{
    QString out = QStringLiteral("## name: %1\n## From Zirah Terminal\n\n").arg(s.name);
    out += QStringLiteral("foreground %1\nbackground %2\ncursor %3\ncursor_text_color %4\n").arg(lowerHex(s.fg), lowerHex(s.bg), lowerHex(s.cursor), lowerHex(s.bg));
    // kitty draws selected text black unless told: "none" keeps its own colour
    out += QStringLiteral("selection_foreground none\nselection_background %1\n\n").arg(lowerHex(s.selection));
    for (int i = 0; i < 16; ++i) out += QStringLiteral("color%1 %2\n").arg(i).arg(lowerHex(s.palette[i]));
    return out.toUtf8();
}

QByteArray writeAlacritty(const Raw &s)
{
    QString out = QStringLiteral("# %1, from Zirah Terminal\n\n").arg(s.name);
    out += QStringLiteral("[colors.primary]\nbackground = \"%1\"\nforeground = \"%2\"\n\n").arg(lowerHex(s.bg), lowerHex(s.fg));
    out += QStringLiteral("[colors.cursor]\ntext = \"%1\"\ncursor = \"%2\"\n\n").arg(lowerHex(s.bg), lowerHex(s.cursor));
    out += QStringLiteral("[colors.selection]\ntext = \"CellForeground\"\nbackground = \"%1\"\n").arg(lowerHex(s.selection));
    for (int half = 0; half < 2; ++half) {
        out += half == 0 ? QLatin1String("\n[colors.normal]\n") : QLatin1String("\n[colors.bright]\n");
        for (int i = 0; i < 8; ++i) out += QStringLiteral("%1 = \"%2\"\n").arg(QLatin1String(kAnsiNames[i]), lowerHex(s.palette[half * 8 + i]));
    }
    return out.toUtf8();
}

QByteArray writeWezTerm(const Raw &s)
{
    const auto list = [&s](int from) {
        QStringList l;
        for (int i = from; i < from + 8; ++i) l << QLatin1Char('"') + lowerHex(s.palette[i]) + QLatin1Char('"');
        return QLatin1Char('[') + l.join(QLatin1String(", ")) + QLatin1Char(']');
    };
    QString out = QStringLiteral("# %1, from Zirah Terminal\n\n[colors]\n").arg(s.name);
    out += QStringLiteral("foreground = \"%1\"\nbackground = \"%2\"\ncursor_bg = \"%3\"\ncursor_fg = \"%4\"\ncursor_border = \"%3\"\n")
               .arg(lowerHex(s.fg), lowerHex(s.bg), lowerHex(s.cursor), lowerHex(s.bg));
    out += QStringLiteral("selection_bg = \"%1\"\nselection_fg = \"%2\"\n").arg(lowerHex(s.selection), lowerHex(s.fg));
    out += QStringLiteral("ansi = %1\nbrights = %2\n\n[metadata]\nname = %3\n").arg(list(0), list(8), tomlString(s.name));
    return out.toUtf8();
}

QByteArray writeXresources(const Raw &s)
{
    QString out = QStringLiteral("! %1, from Zirah Terminal\n").arg(s.name);
    out += QStringLiteral("*.foreground: %1\n*.background: %2\n*.cursorColor: %3\n*.highlightColor: %4\n")
               .arg(lowerHex(s.fg), lowerHex(s.bg), lowerHex(s.cursor), lowerHex(s.selection));
    for (int i = 0; i < 16; ++i) out += QStringLiteral("*.color%1: %2\n").arg(i).arg(lowerHex(s.palette[i]));
    return out.toUtf8();
}

// base16 has sixteen slots and no room for everything: its ANSI 0 is the
// page, 7 the text, and the bright colours repeat the normal ones. The slots
// terminals don't use get colours that suit the rest
QByteArray writeBase16(const Raw &s)
{
    const auto plain = [](const QColor &c) { return lowerHex(c).mid(1); };
    const Hsl red = hslOf(s.palette[1]), yellow = hslOf(s.palette[3]);
    const double orangeHue = (red.h < 0 || yellow.h < 0) ? 30 : std::fmod(red.h + hueDistance(red.h, yellow.h) / 2, 360.0);
    const std::array<QColor, 16> base = {
        s.bg,                                                            // base00 page
        mix(s.bg, s.fg, 0.08),                                           // base01 a little lighter page
        s.selection,                                                     // base02 selection
        s.palette[8],                                                    // base03 comments (bright black)
        mix(s.bg, s.fg, 0.65),                                           // base04 quiet text
        s.fg,                                                            // base05 text
        mix(s.fg, s.palette[15], 0.5),                                   // base06 light text
        s.palette[15],                                                   // base07 brightest
        s.palette[1],                                                    // base08 red
        fromHsl(orangeHue, (red.s + yellow.s) / 2, (red.l + yellow.l) / 2),   // base09 orange
        s.palette[3],                                                    // base0A yellow
        s.palette[2],                                                    // base0B green
        s.palette[6],                                                    // base0C cyan
        s.palette[4],                                                    // base0D blue
        s.palette[5],                                                    // base0E magenta
        darkerOf(s.palette[1]),                                          // base0F brown
    };
    QString name = s.name;
    name.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('"'), QLatin1String("\\\""));
    QString out = QStringLiteral("scheme: \"%1\"\nauthor: \"Zirah Terminal\"\n").arg(name);
    for (int n = 0; n < 16; ++n) out += QStringLiteral("base0%1: \"%2\"\n").arg(QString::number(n, 16).toUpper(), plain(base[n]));
    return out.toUtf8();
}

// ---- Colours from a picture ------------------------------------------------------------

struct Swatch
{
    QColor colour;
    double weight;   // its share of the picture, 0..1
};

// The picture's main colours by median cut: the box of colours with the
// widest spread is split at its middle until there are `most`. The same
// picture always gives the same colours
QList<Swatch> dominantColours(const QImage &image, int most)
{
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    std::vector<QRgb> px;
    px.reserve(size_t(img.width()) * img.height());
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(line[x]) >= 128) px.push_back(line[x] | 0xFF000000u);
    }
    if (px.empty()) return {};
    struct Box
    {
        size_t from, to;
    };
    std::vector<Box> boxes{{0, px.size()}};
    while (int(boxes.size()) < most) {
        int pick = -1, channel = 0;
        double best = 0;
        for (int i = 0; i < int(boxes.size()); ++i) {
            const Box &b = boxes[i];
            if (b.to - b.from < 2) continue;
            int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
            for (size_t k = b.from; k < b.to; ++k) {
                const int v[3] = {qRed(px[k]), qGreen(px[k]), qBlue(px[k])};
                for (int c = 0; c < 3; ++c) lo[c] = std::min(lo[c], v[c]), hi[c] = std::max(hi[c], v[c]);
            }
            int widest = 0;
            for (int c = 1; c < 3; ++c)
                if (hi[c] - lo[c] > hi[widest] - lo[widest]) widest = c;
            const int range = hi[widest] - lo[widest];
            const double score = range * std::sqrt(double(b.to - b.from));
            if (range > 0 && score > best) {
                best = score;
                pick = i;
                channel = widest;
            }
        }
        if (pick < 0) break;
        const Box b = boxes[pick];
        const int shift = channel == 0 ? 16 : channel == 1 ? 8 : 0;
        // A full order (the channel, then the whole colour), so ties can't move
        std::sort(px.begin() + b.from, px.begin() + b.to, [shift](QRgb p, QRgb q) {
            const uint x = (p >> shift) & 0xFF, y = (q >> shift) & 0xFF;
            return x != y ? x < y : (p & 0xFFFFFF) < (q & 0xFFFFFF);
        });
        const size_t mid = b.from + (b.to - b.from) / 2;
        boxes[pick] = {b.from, mid};
        boxes.push_back({mid, b.to});
    }
    QList<Swatch> out;
    for (const Box &b : boxes) {
        qint64 r = 0, g = 0, bl = 0;
        for (size_t k = b.from; k < b.to; ++k) r += qRed(px[k]), g += qGreen(px[k]), bl += qBlue(px[k]);
        const qint64 n = qint64(b.to - b.from);
        out << Swatch{QColor(int((r + n / 2) / n), int((g + n / 2) / n), int((bl + n / 2) / n)), double(n) / px.size()};
    }
    std::sort(out.begin(), out.end(), [](const Swatch &a, const Swatch &b) {
        return a.weight != b.weight ? a.weight > b.weight : a.colour.rgb() < b.colour.rgb();
    });
    return out;
}

// Zirah's "Colours from the wallpaper": the page from the picture's commonest
// calm colour, the six colours programs use most from the picture where it
// has them, and every colour made to read on the page
QVariantMap pictureScheme(const QList<Swatch> &swatches, bool dark)
{
    // The page: the commonest calm colour, made deep (dark) or pale (light)
    const Swatch *calm = nullptr;
    for (const Swatch &s : swatches)
        if (chroma(s.colour) <= 0.35) {
            calm = &s;
            break;
        }
    if (!calm) calm = &swatches.first();
    const Hsl base = hslOf(calm->colour);
    const double tint = base.h < 0 ? 0 : base.s;
    Raw s;
    s.name = QStringLiteral("From the wallpaper");
    s.bg = dark ? fromHsl(base.h, std::min(tint, 0.35), 0.09) : fromHsl(base.h, std::min(tint, 0.40), 0.94);
    s.fg = fixColour(dark ? fromHsl(base.h, std::min(tint, 0.20), 0.88) : fromHsl(base.h, std::min(tint, 0.25), 0.15), s.bg, 11);

    // Colours made up from nothing stay colours even in a grey picture
    double saturation = 0;
    for (const Swatch &sw : swatches) {
        const Hsl x = hslOf(sw.colour);
        saturation += (x.h < 0 ? 0 : x.s) * sw.weight;
    }
    saturation = qBound(0.45, saturation, 0.85);

    // Red, green, yellow, blue, magenta, cyan. A picture colour serves only
    // the one it is nearest, so an orange can't make red and yellow alike
    static const double hues[6] = {0, 125, 50, 215, 295, 185};
    const auto nearestOf = [](double h) {
        int best = 0;
        for (int t = 1; t < 6; ++t)
            if (hueDistance(h, hues[t]) < hueDistance(h, hues[best])) best = t;
        return best;
    };
    for (int t = 0; t < 6; ++t) {
        const Swatch *found = nullptr;
        double closest = 35.0001;
        for (const Swatch &sw : swatches) {
            const Hsl x = hslOf(sw.colour);
            if (x.h < 0 || chroma(sw.colour) < 0.15 || x.l < 0.08 || x.l > 0.95 || nearestOf(x.h) != t) continue;
            if (const double d = hueDistance(x.h, hues[t]); d < closest) {
                closest = d;
                found = &sw;
            }
        }
        QColor c;
        if (found) {
            const Hsl x = hslOf(found->colour);
            c = fromHsl(x.h, std::max(x.s, 0.35), x.l);
        } else c = fromHsl(hues[t], saturation, dark ? 0.62 : 0.40);
        // On a light page the normal ones go a step darker, so the bright
        // ones can be lighter and still read
        const QColor normal = fixColour(c, s.bg, dark ? kReads : 5.5);
        const Hsl n = hslOf(normal);
        const QColor bright = fixColour(fromHsl(n.h, n.s, dark ? n.l + (1 - n.l) * 0.35 : n.l + 0.10), s.bg, kReads);
        s.palette[1 + t] = normal;
        s.palette[9 + t] = bright;
    }

    // Black and white: black near the page, bright black quieter (comments),
    // white and bright white strong
    if (dark) {
        s.palette[0] = fromHsl(base.h, std::min(tint, 0.30), 0.17);
        s.palette[8] = fixColour(fromHsl(base.h, std::min(tint, 0.18), 0.42), s.bg, 3);
        s.palette[7] = fixColour(fromHsl(base.h, std::min(tint, 0.12), 0.78), s.bg, 7);
        s.palette[15] = fixColour(fromHsl(base.h, std::min(tint, 0.10), 0.96), s.bg, 7);
    } else {
        s.palette[0] = fromHsl(base.h, std::min(tint, 0.25), 0.16);
        s.palette[8] = fixColour(fromHsl(base.h, std::min(tint, 0.12), 0.55), s.bg, 3);
        s.palette[7] = fixColour(fromHsl(base.h, std::min(tint, 0.12), 0.36), s.bg, 7);
        s.palette[15] = fixColour(fromHsl(base.h, std::min(tint, 0.15), 0.08), s.bg, 7);
    }

    // The cursor: the picture's strongest colour, if it has one
    const Swatch *accent = nullptr;
    for (const Swatch &sw : swatches)
        if (chroma(sw.colour) >= 0.25 && (!accent || sw.weight * chroma(sw.colour) > accent->weight * chroma(accent->colour))) accent = &sw;
    s.cursor = accent ? fixColour(accent->colour, s.bg, kReads) : s.fg;
    // The selection leans toward it, as far as the text still reads on it
    const QColor toward = accent ? s.cursor : s.fg;
    for (double t = 0.35; t > 0.09; t -= 0.05) {
        s.selection = mix(s.bg, toward, t);
        if (contrastOf(s.fg, s.selection) >= kReads) break;
    }
    return schemeMap(s);
}

// ---- Background pictures ---------------------------------------------------------------

struct Job
{
    QString path, fit, folder, keyTag;
    QSize page;
    QColor pageColour, text;
    double fade = 0;
    int soften = 0;
    bool mono = false, adaptive = true;
};

// The checks every picture passes before it is decoded
bool pictureFits(const QString &path, QImageReader &reader, QString *why)
{
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile()) {
        *why = QCoreApplication::translate("SchemeTools", "Zirah couldn’t find that picture.");
        return false;
    }
    if (info.size() > kMostPictureBytes) {
        *why = QCoreApplication::translate("SchemeTools", "That picture is over 60 MB, too big to use.");
        return false;
    }
    const QSize size = reader.size();
    if (!size.isValid()) {
        *why = QCoreApplication::translate("SchemeTools", "Zirah couldn’t read that picture.");
        return false;
    }
    if (qint64(size.width()) * size.height() > kMostPixels) {
        *why = QCoreApplication::translate("SchemeTools", "That picture has over 100 megapixels, too many to use.");
        return false;
    }
    return true;
}

// Three box blurs in a row look like a Gaussian one. Each is a running sum,
// so a wide radius costs no more than a narrow one. Every byte of the `step`
// bytes in a pixel is blurred, which suits both RGB32 (its alpha byte stays
// 255) and a plain grey plane
void boxBlur(uchar *bits, int w, int h, qsizetype stride, int step, int r, const std::function<bool()> &stale)
{
    if (r < 1 || w < 1 || h < 1) return;
    const int span = 2 * r + 1;
    const qsizetype rowBytes = qsizetype(w) * step;
    std::vector<uchar> src(size_t(h) * rowBytes);
    std::vector<int> sum(rowBytes);
    for (int pass = 0; pass < 3; ++pass) {
        if (stale()) return;
        // Along each row
        for (int y = 0; y < h; ++y) {
            uchar *row = bits + y * stride;
            std::memcpy(src.data(), row, rowBytes);
            for (int c = 0; c < step; ++c) {
                int s = 0;
                for (int k = -r; k <= r; ++k) s += src[qBound(0, k, w - 1) * step + c];
                for (int x = 0; x < w; ++x) {
                    row[x * step + c] = uchar((s + span / 2) / span);
                    s += src[std::min(x + r + 1, w - 1) * step + c] - src[std::max(x - r, 0) * step + c];
                }
            }
        }
        // Down each column, a whole row of sums at a time, in memory order
        for (int y = 0; y < h; ++y) std::memcpy(src.data() + y * rowBytes, bits + y * stride, rowBytes);
        const auto source = [&](int y) { return src.data() + qBound(0, y, h - 1) * rowBytes; };
        std::fill(sum.begin(), sum.end(), 0);
        for (int k = -r; k <= r; ++k) {
            const uchar *s = source(k);
            for (qsizetype i = 0; i < rowBytes; ++i) sum[i] += s[i];
        }
        for (int y = 0; y < h; ++y) {
            uchar *row = bits + y * stride;
            for (qsizetype i = 0; i < rowBytes; ++i) row[i] = uchar((sum[i] + span / 2) / span);
            const uchar *add = source(y + r + 1), *sub = source(y - r);
            for (qsizetype i = 0; i < rowBytes; ++i) sum[i] += add[i] - sub[i];
        }
    }
}

// Zirah's one-bit Mono theme: the picture as white lines on black. Sobel finds
// where the picture changes; the strongest tenth of those changes are drawn,
// never faint ones (noise, soft gradients). Softening smooths the picture
// first, which leaves fewer, calmer lines
QImage lineArt(const QImage &img, int soften, const std::function<bool()> &stale)
{
    const int w = img.width(), h = img.height();
    std::vector<uchar> grey(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) grey[size_t(y) * w + x] = uchar((qRed(line[x]) * 54 + qGreen(line[x]) * 183 + qBlue(line[x]) * 19) >> 8);
    }
    boxBlur(grey.data(), w, h, w, 1, soften, stale);
    constexpr int kTop = 1443;   // the strongest 8-bit Sobel answer is √(1020² + 1020²)
    std::vector<quint16> edge(size_t(w) * h, 0);
    std::vector<qint64> histogram(kTop + 1, 0);
    const auto g = [&](int x, int y) { return int(grey[size_t(y) * w + x]); };
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x) {
            const int gx = g(x + 1, y - 1) + 2 * g(x + 1, y) + g(x + 1, y + 1) - g(x - 1, y - 1) - 2 * g(x - 1, y) - g(x - 1, y + 1);
            const int gy = g(x - 1, y + 1) + 2 * g(x, y + 1) + g(x + 1, y + 1) - g(x - 1, y - 1) - 2 * g(x, y - 1) - g(x + 1, y - 1);
            const int m = std::min(kTop, int(std::sqrt(double(gx * gx + gy * gy))));
            edge[size_t(y) * w + x] = quint16(m);
            ++histogram[m];
        }
    const qint64 inner = qint64(std::max(0, w - 2)) * std::max(0, h - 2);
    // Fewer changes than a tenth of the picture: every one of them counts
    qint64 seen = 0;
    int cut = 1;
    for (int v = kTop; v > 0; --v) {
        seen += histogram[v];
        if (seen >= inner / 10) {
            cut = v;
            break;
        }
    }
    const int threshold = std::max(cut, 64);
    QImage out(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) line[x] = edge[size_t(y) * w + x] >= threshold ? 0xFFFFFFFFu : 0xFF000000u;
    }
    return out;
}

// The page colour laid over the picture: 0 none, 0.9 nearly all page
void fadeTo(QImage &img, QRgb page, double amount)
{
    const int a = qRound(amount * 256);
    if (a <= 0) return;
    const int r = qRed(page) * a + 128, g = qGreen(page) * a + 128, b = qBlue(page) * a + 128, keep = 256 - a;
    for (int y = 0; y < img.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) line[x] = qRgb((qRed(line[x]) * keep + r) >> 8, (qGreen(line[x]) * keep + g) >> 8, (qBlue(line[x]) * keep + b) >> 8);
    }
}

// The pixel faded toward the page just far enough for text to read on it
QRgb fadedUntilReads(QRgb p, QRgb page, double textLum)
{
    const auto at = [&](double t) {
        return qRgb(qRound(qRed(p) + (qRed(page) - qRed(p)) * t), qRound(qGreen(p) + (qGreen(page) - qGreen(p)) * t), qRound(qBlue(p) + (qBlue(page) - qBlue(p)) * t));
    };
    double lo = 0, hi = 1;
    for (int i = 0; i < 12; ++i) {
        const double mid = (lo + hi) / 2;
        (ratio(textLum, luminance(at(mid))) >= kReads ? hi : lo) = mid;
    }
    return at(hi);
}

// "Zirah fades the picture more only where it gets too bright" (or too dark,
// under dark text). Neighbouring pixels often share a colour, so answers are
// kept in a small table
void fadeWhereNeeded(QImage &img, QRgb page, double textLum, const std::function<bool()> &stale)
{
    // A page text doesn't read on can't help: leave the picture as it is
    if (ratio(textLum, luminance(page)) < kReads) return;
    std::vector<quint64> known(1 << 16, 0);
    for (int y = 0; y < img.height(); ++y) {
        if ((y & 63) == 0 && stale()) return;
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (ratio(textLum, luminance(line[x])) >= kReads) continue;
            const quint32 rgb = line[x] & 0xFFFFFF, tag = 0x1000000u | rgb;
            quint64 &slot = known[(rgb * 2654435761u) >> 16];
            if (quint32(slot >> 32) != tag) slot = (quint64(tag) << 32) | (fadedUntilReads(line[x], page, textLum) & 0xFFFFFF);
            line[x] = 0xFF000000u | quint32(slot & 0xFFFFFF);
        }
    }
}

struct Reading
{
    double lowest = 21;
    std::array<double, kStrips> strips;
};

// The lowest text contrast over the picture, and in each of 40 strips left to right
Reading readingOf(const QImage &img, double textLum)
{
    const int w = img.width(), h = img.height();
    std::vector<double> columns(w, 21.0);
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) columns[x] = std::min(columns[x], ratio(textLum, luminance(line[x])));
    }
    Reading r;
    r.strips.fill(21);
    for (int s = 0; s < kStrips && w > 0; ++s) {
        const int from = std::min(w - 1, int(qint64(s) * w / kStrips));
        const int to = qBound(from + 1, int(qint64(s + 1) * w / kStrips), w);
        for (int x = from; x < to; ++x) r.strips[s] = std::min(r.strips[s], columns[x]);
        r.lowest = std::min(r.lowest, r.strips[s]);
    }
    return r;
}

// One decimal, rounded down, so 4.49 never shows as 4.5
double oneDecimal(double v) { return std::floor(v * 10 + 1e-6) / 10; }

QVariantMap resultOf(const QString &file, const QSize &size, double lowest, double before, const QVariantList &curve)
{
    return {{QStringLiteral("file"), QUrl::fromLocalFile(file).toString()},
            {QStringLiteral("minContrast"), lowest},
            {QStringLiteral("before"), before},
            {QStringLiteral("curve"), curve},
            {QStringLiteral("width"), size.width()},
            {QStringLiteral("height"), size.height()}};
}

// A picture made earlier for the same request: its numbers ride in the PNG
QVariantMap madeBefore(const QString &file)
{
    if (!QFileInfo::exists(file)) return {};
    QImageReader reader(file, "png");
    const QJsonObject o = QJsonDocument::fromJson(reader.text(QLatin1String(kStatsKey)).toUtf8()).object();
    const QSize size = reader.size();
    const QVariantList curve = o.value(u"curve").toArray().toVariantList();
    if (!size.isValid() || curve.size() != kStrips) return {};
    return resultOf(file, size, o.value(u"min").toDouble(), o.value(u"before").toDouble(), curve);
}

// The background itself, on a worker thread: nothing here touches SchemeTools.
// An empty map and an empty `why` mean a newer request took over
QVariantMap makeBackground(const Job &job, QString *why, const std::function<bool()> &stale)
{
    QImageReader reader(job.path);
    reader.setAutoTransform(true);
    if (!pictureFits(job.path, reader, why)) return {};
    const bool tile = job.fit == u"tile";
    const QSize page = job.page.boundedTo(QSize(kMostPageSide, kMostPageSide));
    if (!tile && (page.width() < 1 || page.height() < 1)) {
        *why = QCoreApplication::translate("SchemeTools", "The window has no size yet.");
        return {};
    }
    if (!tile && qint64(page.width()) * page.height() > kMostPagePixels) {
        *why = QCoreApplication::translate("SchemeTools", "The window is too big for a background picture.");
        return {};
    }

    // The same request gives the same file, which is used again as it is
    const QFileInfo info(job.path);
    const QStringList recipe = {QStringLiteral("1"), job.path, QString::number(info.size()), QString::number(info.lastModified().toMSecsSinceEpoch()),
                                QString::number(page.width()), QString::number(page.height()), job.fit, upperHex(job.pageColour), upperHex(job.text),
                                QString::number(job.fade, 'f', 3), QString::number(job.soften), job.mono ? QStringLiteral("mono") : QString(),
                                job.adaptive ? QStringLiteral("adaptive") : QString()};
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(recipe.join(QLatin1Char('\n')).toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
    const QString out = job.folder + QLatin1Char('/') + (job.keyTag.isEmpty() ? QStringLiteral("any") : job.keyTag) + QLatin1Char('-') + hash + QLatin1String(".png");
    if (!QDir().mkpath(job.folder)) {
        *why = QCoreApplication::translate("SchemeTools", "Zirah couldn’t keep the background picture: its folder can’t be made.");
        return {};
    }
    QFile::setPermissions(job.folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    if (const QVariantMap again = madeBefore(out); !again.isEmpty()) return again;

    // Decode only what's needed. Sizes are worked out as the picture is shown
    // (turned by its camera tag); the reader wants them as they are stored
    const QSize stored = reader.size();
    const bool turned = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
    const QSize shown = turned ? stored.transposed() : stored;
    QSize canvas = page, decode;
    QRect clip;
    if (tile) {
        decode = shown.width() > 1024 || shown.height() > 1024 ? shown.scaled(1024, 1024, Qt::KeepAspectRatio) : shown;
        canvas = decode.expandedTo(QSize(1, 1));
    } else if (job.fit == u"fit") {
        decode = shown.scaled(page, Qt::KeepAspectRatio);
    } else if (job.fit == u"centre") {
        const QSize part = shown.boundedTo(page);
        clip = QRect(QPoint((shown.width() - part.width()) / 2, (shown.height() - part.height()) / 2), part);
    } else {
        // Fill: the middle of the picture in the page's shape, scaled to the page
        QSize part = shown;
        if (qint64(shown.width()) * page.height() > qint64(shown.height()) * page.width())
            part.setWidth(std::max(1, int(qint64(shown.height()) * page.width() / page.height())));
        else
            part.setHeight(std::max(1, int(qint64(shown.width()) * page.height() / page.width())));
        clip = QRect(QPoint((shown.width() - part.width()) / 2, (shown.height() - part.height()) / 2), part);
        decode = page;
    }
    // A centred part maps to a centred part however the picture is turned
    if (clip.isValid() && clip.size() != shown) reader.setClipRect(turned ? QRect(QPoint(clip.y(), clip.x()), clip.size().transposed()) : clip);
    if (decode.isValid()) {
        decode = decode.expandedTo(QSize(1, 1));
        if (decode != (clip.isValid() ? clip.size() : shown)) reader.setScaledSize(turned ? decode.transposed() : decode);
    }
    const QImage picture = reader.read();
    if (picture.isNull()) {
        *why = QCoreApplication::translate("SchemeTools", "Zirah couldn’t read that picture.");
        return {};
    }
    if (stale()) return {};

    QImage img(canvas, QImage::Format_RGB32);
    img.fill(job.pageColour);
    {
        QPainter p(&img);
        p.drawImage(QPoint((canvas.width() - picture.width()) / 2, (canvas.height() - picture.height()) / 2), picture);
    }
    if (job.mono) img = lineArt(img, job.soften, stale);
    else boxBlur(img.bits(), img.width(), img.height(), img.bytesPerLine(), 4, job.soften, stale);
    if (stale()) return {};
    const QRgb pageRgb = opaque(job.pageColour).rgb();
    fadeTo(img, pageRgb, job.fade);

    const double textLum = luminance(job.text);
    const Reading before = readingOf(img, textLum);
    Reading after = before;
    if (job.adaptive && before.lowest < kReads) {
        fadeWhereNeeded(img, pageRgb, textLum, stale);
        if (stale()) return {};
        after = readingOf(img, textLum);
    }

    QVariantList curve;
    QJsonArray curveJson;
    for (const double v : after.strips) {
        curve << oneDecimal(v);
        curveJson.append(oneDecimal(v));
    }
    if (stale()) return {};
    const QJsonObject stats{{QStringLiteral("min"), oneDecimal(after.lowest)}, {QStringLiteral("before"), oneDecimal(before.lowest)}, {QStringLiteral("curve"), curveJson}};
    QSaveFile save(out);
    QImageWriter writer(&save, "png");
    writer.setText(QLatin1String(kStatsKey), QString::fromUtf8(QJsonDocument(stats).toJson(QJsonDocument::Compact)));
    // Light squeezing: the file lives in memory (the runtime folder), for this session only
    writer.setQuality(70);
    if (!save.open(QIODevice::WriteOnly) || !writer.write(img) || !save.commit()) {
        *why = QCoreApplication::translate("SchemeTools", "Zirah couldn’t keep the background picture. Is the memory for this session full?");
        return {};
    }
    return resultOf(out, img.size(), oneDecimal(after.lowest), oneDecimal(before.lowest), curve);
}
} // namespace

// ---- SchemeTools -----------------------------------------------------------------------

SchemeTools::SchemeTools(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(2);
    // Qt refuses to decode pictures over 256 MB; Zirah takes up to 100
    // megapixels (400 MB at 4 bytes each), checked before decoding. The
    // limit is the whole program's, so it is only ever raised
    const int limit = QImageReader::allocationLimit();
    if (limit != 0 && limit < 400) QImageReader::setAllocationLimit(400);
}

SchemeTools::~SchemeTools()
{
    // Every worker gives up at its next check; waiting is then short
    for (const auto &turn : std::as_const(m_turns)) turn->store(~quint64(0));
    m_pool.clear();
    m_pool.waitForDone();
}

SchemeTools *SchemeTools::instance()
{
    static SchemeTools *tools = new SchemeTools(qApp);
    return tools;
}

SchemeTools *SchemeTools::create(QQmlEngine *, QJSEngine *)
{
    SchemeTools *tools = instance();
    QJSEngine::setObjectOwnership(tools, QJSEngine::CppOwnership);
    return tools;
}

QVariantList SchemeTools::formats() const
{
    static const char *const list[][3] = {
        {"iterm2", "iTerm2", ".itermcolors"},
        {"ghostty", "Ghostty", ""},
        {"windows-terminal", "Windows Terminal", ".json"},
        {"kitty", "kitty", ".conf"},
        {"alacritty", "Alacritty", ".toml"},
        {"wezterm", "WezTerm", ".toml"},
        {"xresources", "Xresources", ".Xresources"},
        {"base16", "base16", ".yaml"},
    };
    QVariantList out;
    for (const auto &f : list)
        out << QVariantMap{{QStringLiteral("id"), QString::fromLatin1(f[0])}, {QStringLiteral("name"), QString::fromLatin1(f[1])}, {QStringLiteral("ext"), QString::fromLatin1(f[2])}};
    return out;
}

QVariantMap SchemeTools::readFile(const QString &path) const
{
    const auto fail = [](const QString &why) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), why}, {QStringLiteral("format"), QString()}, {QStringLiteral("scheme"), QVariantMap()}};
    };
    const QString file = localPath(path);
    const QFileInfo info(file);
    if (file.isEmpty() || !info.exists()) return fail(tr("Zirah couldn’t find that file."));
    if (!info.isFile()) return fail(tr("That’s a folder, not a colour file."));
    if (info.size() > kMostSchemeBytes) return fail(tr("That file is over 1 MB, too big to be a colour scheme."));
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return fail(tr("Zirah couldn’t open that file. Is it yours?"));
    const QByteArray data = f.read(kMostSchemeBytes + 1);
    if (data.size() > kMostSchemeBytes) return fail(tr("That file is over 1 MB, too big to be a colour scheme."));
    Raw raw;
    const QString format = readAny(data, raw);
    if (format.isEmpty())
        return fail(tr("Zirah found no colours it knows in that file. It reads colour files from iTerm2, Ghostty, Windows Terminal, "
                       "kitty, Alacritty, WezTerm, Xresources and base16."));
    QString name = info.completeBaseName();
    if (name.isEmpty()) name = info.fileName();
    while (name.startsWith(QLatin1Char('.'))) name.remove(0, 1);
    return {{QStringLiteral("ok"), true}, {QStringLiteral("error"), QString()}, {QStringLiteral("format"), format}, {QStringLiteral("scheme"), finish(raw, name)}};
}

QString SchemeTools::writeFile(const QVariantMap &scheme, const QString &format, const QString &path) const
{
    const QString file = localPath(path);
    if (file.isEmpty()) return tr("Choose where to save the colours first.");
    Raw s;
    QString why;
    if (!fromMap(scheme, s, &why)) return why;
    QByteArray bytes;
    if (format == u"iterm2") bytes = writeIterm(s);
    else if (format == u"ghostty") bytes = writeGhostty(s);
    else if (format == u"windows-terminal") bytes = writeWindows(s);
    else if (format == u"kitty") bytes = writeKitty(s);
    else if (format == u"alacritty") bytes = writeAlacritty(s);
    else if (format == u"wezterm") bytes = writeWezTerm(s);
    else if (format == u"xresources") bytes = writeXresources(s);
    else if (format == u"base16") bytes = writeBase16(s);
    else return tr("Zirah doesn’t know how to write colours for “%1”.").arg(format);
    if (!QFileInfo(file).dir().exists()) return tr("The folder to save in isn’t there any more.");
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return tr("Zirah couldn’t save the colours there. Is the folder yours?");
    if (f.write(bytes) != bytes.size() || !f.commit()) return tr("Zirah couldn’t finish saving the colours. Is the disk full?");
    return {};
}

QVariantMap SchemeTools::fromPicture(const QString &path, bool dark) const
{
    const QString file = localPath(path);
    QImageReader reader(file);
    QString why;
    if (!pictureFits(file, reader, &why)) return {{QStringLiteral("error"), why}};
    // 200 pixels across is plenty to tell a picture's colours
    const QSize size = reader.size();
    if (size.width() > 200 || size.height() > 200) reader.setScaledSize(size.scaled(200, 200, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    const QImage image = reader.read();
    if (image.isNull()) return {{QStringLiteral("error"), tr("Zirah couldn’t read that picture.")}};
    const QList<Swatch> swatches = dominantColours(image, 12);
    if (swatches.isEmpty()) return {{QStringLiteral("error"), tr("That picture is see-through all over, so it has no colours to use.")}};
    return pictureScheme(swatches, dark);
}

double SchemeTools::contrast(const QColor &a, const QColor &b) const
{
    if (!a.isValid() || !b.isValid()) return 1;
    return contrastOf(a, b);
}

QColor SchemeTools::fix(const QColor &c, const QColor &bg, double target) const
{
    if (!c.isValid() || !bg.isValid()) return c;
    if (contrastOf(opaque(c), opaque(bg)) >= target) return c;
    return fixColour(c, bg, qBound(1.0, target, 21.0));
}

QString SchemeTools::prepare(const QVariantMap &request)
{
    const QString id = QStringLiteral("p%1").arg(++m_next);
    const QString key = request.value(QStringLiteral("key")).toString();
    std::shared_ptr<std::atomic<quint64>> turn;
    if (key.isEmpty()) turn = std::make_shared<std::atomic<quint64>>(0);
    else {
        auto &t = m_turns[key];
        if (!t) t = std::make_shared<std::atomic<quint64>>(0);
        turn = t;
    }
    const quint64 mine = ++*turn;

    // The worker gets its own copies of everything
    Job job;
    job.path = localPath(request.value(QStringLiteral("path")).toString());
    job.fit = request.value(QStringLiteral("fit")).toString().toLower();
    if (job.fit == u"center") job.fit = QStringLiteral("centre");
    if (job.fit != u"fit" && job.fit != u"centre" && job.fit != u"tile") job.fit = QStringLiteral("fill");
    job.page = QSize(qRound(request.value(QStringLiteral("width")).toDouble()), qRound(request.value(QStringLiteral("height")).toDouble()));
    job.pageColour = colourOf(request.value(QStringLiteral("page")));
    if (!job.pageColour.isValid()) job.pageColour = Qt::black;
    job.pageColour = opaque(job.pageColour);
    job.text = colourOf(request.value(QStringLiteral("text")));
    job.text = job.text.isValid() ? over(job.text, job.pageColour) : (isDark(job.pageColour) ? QColor(Qt::white) : QColor(Qt::black));
    job.fade = qBound(0.0, request.value(QStringLiteral("fade")).toDouble(), 0.9);
    job.soften = qBound(0, qRound(request.value(QStringLiteral("soften")).toDouble()), 20);
    job.mono = request.value(QStringLiteral("mono")).toBool();
    job.adaptive = request.value(QStringLiteral("adaptive"), true).toBool();
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) runtime = QDir::tempPath();
    job.folder = runtime + QLatin1String("/zirah-terminal");
    if (!key.isEmpty()) job.keyTag = QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().left(10));

    m_pool.start([self = QPointer<SchemeTools>(this), id, job, turn, mine] {
        const auto stale = [&turn, mine] { return turn->load() != mine; };
        QString why;
        const QVariantMap result = makeBackground(job, &why, stale);
        if (stale()) return;
        QMetaObject::invokeMethod(
            qApp,
            [self, id, result, why, turn, mine, folder = job.folder, keyTag = job.keyTag] {
                if (!self || turn->load() != mine) return;
                if (result.isEmpty()) {
                    emit self->failed(id, why);
                    return;
                }
                // The newest picture for this key: older ones' files go
                if (!keyTag.isEmpty()) {
                    const QString mineName = QFileInfo(QUrl(result.value(QStringLiteral("file")).toString()).toLocalFile()).fileName();
                    QDir dir(folder);
                    for (const QString &name : dir.entryList({keyTag + QLatin1String("-*.png")}, QDir::Files))
                        if (name != mineName) dir.remove(name);
                }
                emit self->prepared(id, result);
            },
            Qt::QueuedConnection);
    });
    return id;
}
