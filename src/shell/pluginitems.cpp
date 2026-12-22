#include "pluginitems.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QVariantList>

namespace zirah::pluginitems
{
const QStringList &symbols()
{
    static const QStringList s{"tomato", "timer", "clock", "star", "heart", "sun", "moon", "cloud", "rain", "snow", "music", "book",
                               "cup", "ball", "leaf", "flag", "bolt", "home", "chart", "check", "pause", "play", "skip", "plus",
                               "minus", "bell-off", "puzzle"};
    return s;
}

const QStringList &zirahOnly()
{
    static const QStringList s{"shield", "network", "wifi", "camera", "microphone", "mic", "lock", "key", "password"};
    return s;
}

QString symbol(const QString &asked)
{
    const QString s = asked.trimmed().toLower();
    return symbols().contains(s) ? s : QStringLiteral("puzzle");
}

static bool shownChar(char32_t c)
{
    if (c < 0x20 || (c >= 0x7f && c < 0xa0)) return false;       // control characters
    if (c == 0x061c || c == 0x200e || c == 0x200f) return false;  // direction marks
    if (c >= 0x202a && c <= 0x202e) return false;                 // embeddings and overrides
    if (c >= 0x2066 && c <= 0x2069) return false;                 // isolates (the shell adds its own)
    if (c == 0xfeff || (c >= 0x200b && c <= 0x200d) || c == 0x2028 || c == 0x2029) return false;
    if (c >= 0xfff9 && c <= 0xfffb) return false;                 // interlinear annotations
    if ((c & 0xfffe) == 0xfffe || (c >= 0xe0000 && c <= 0xe007f)) return false;   // noncharacters, tags
    return true;
}

QString text(const QString &asked, int max)
{
    // Whitespace becomes single spaces, nothing that isn't shown is kept
    QList<char32_t> u;
    bool space = false;
    for (char32_t c : asked.toUcs4()) {
        if (c == '\t' || c == '\n' || c == '\r' || c == ' ' || c == 0xa0 || c == 0x3000) {
            space = !u.isEmpty();
            continue;
        }
        if (!shownChar(c)) continue;
        if (space) u << char32_t(' ');
        space = false;
        u << c;
        if (u.size() > max + 1) break;   // enough to know it's cut
    }
    if (max > 0 && u.size() > max) {
        u.resize(max - 1);
        while (!u.isEmpty() && u.last() == ' ') u.removeLast();
        u << char32_t(0x2026);
    }
    return QString::fromUcs4(u.constData(), u.size());
}

QString id(const QString &asked)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9/#._-]{0,59}$"));
    return re.match(asked).hasMatch() && !asked.contains(QLatin1String("..")) ? asked : QString();
}

static QVariantList rows(const QJsonArray &in)
{
    QVariantList out;
    bool lastLine = true;   // no line first
    for (const QJsonValue &v : in) {
        if (out.size() >= 12) break;
        const QJsonObject r = v.toObject();
        if (r.value(QLatin1String("line")).toBool()) {
            if (!lastLine) out << QVariantMap{{QStringLiteral("line"), true}};
            lastLine = true;
            continue;
        }
        const QString label = text(r.value(QLatin1String("label")).toString(), 40);
        const QString name = text(r.value(QLatin1String("name")).toString(), 40);
        if (label.isEmpty() || name.isEmpty()) continue;
        QVariantMap row{{QStringLiteral("name"), name}, {QStringLiteral("label"), label}, {QStringLiteral("line"), false}};
        const bool radio = r.value(QLatin1String("radio")).toBool();
        const bool check = !radio && r.value(QLatin1String("check")).toBool();
        row.insert(QStringLiteral("radio"), radio);
        row.insert(QStringLiteral("check"), check);
        row.insert(QStringLiteral("on"), (radio || check) && r.value(QLatin1String("on")).toBool());
        const QString sym = r.value(QLatin1String("symbol")).toString();
        row.insert(QStringLiteral("symbol"), sym.isEmpty() || radio || check ? QString() : symbol(sym));
        out << row;
        lastLine = false;
    }
    if (!out.isEmpty() && out.last().toMap().value(QStringLiteral("line")).toBool()) out.removeLast();
    return out;
}

bool read(const QByteArray &line, Line *out, QString *why)
{
    auto no = [why](const char *what) {
        if (why) *why = QString::fromLatin1(what);
        return false;
    };
    if (line.size() > 8192) return no("longer than 8 KB");
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return no("not a JSON object");
    const QJsonObject o = doc.object();
    const QString t = o.value(QLatin1String("t")).toString();
    const QString pid = id(o.value(QLatin1String("id")).toString());
    if (pid.isEmpty()) return no("no usable id");
    Line l;
    l.id = pid;
    if (t == QLatin1String("gone")) {
        const QString k = o.value(QLatin1String("kind")).toString();
        if (k != QLatin1String("item") && k != QLatin1String("tile")) return no("gone what?");
        l.kind = t;
        l.goneKind = k;
        *out = l;
        return true;
    }
    if (t != QLatin1String("item") && t != QLatin1String("tile")) return no("unknown kind");
    l.kind = t;
    QString from = text(o.value(QLatin1String("from")).toString(), 30);
    if (from.isEmpty()) from = pid.section(QLatin1Char('/'), -1);
    l.value.insert(QStringLiteral("id"), pid);
    l.value.insert(QStringLiteral("from"), from);
    l.value.insert(QStringLiteral("symbol"), symbol(o.value(QLatin1String("symbol")).toString()));
    if (t == QLatin1String("item")) {
        l.value.insert(QStringLiteral("text"), text(o.value(QLatin1String("text")).toString(), 24));
        l.value.insert(QStringLiteral("head"), text(o.value(QLatin1String("head")).toString(), 60));
        l.value.insert(QStringLiteral("sub"), text(o.value(QLatin1String("sub")).toString(), 60));
        l.value.insert(QStringLiteral("rows"), rows(o.value(QLatin1String("rows")).toArray()));
    } else {
        QString tx = text(o.value(QLatin1String("text")).toString(), 24);
        if (tx.isEmpty()) tx = from;
        l.value.insert(QStringLiteral("text"), tx);
        l.value.insert(QStringLiteral("sub"), text(o.value(QLatin1String("sub")).toString(), 24));
        l.value.insert(QStringLiteral("on"), o.value(QLatin1String("on")).toBool());
    }
    *out = l;
    return true;
}
}
