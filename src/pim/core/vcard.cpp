#include "vcard.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QUuid>

namespace pim::vcard
{
namespace
{
constexpr qsizetype kMaxCard = 4 * 1024 * 1024;   // pictures included
constexpr int kMaxCards = 5000;

struct Param
{
    QString name, value;   // name upper case
};

struct Line
{
    QString group, name;   // name upper case
    QList<Param> params;
    QByteArray rawValue;   // as written (escaped, maybe encoded)
    QString text;          // the value decoded (quoted-printable, charset); still escaped

    QStringList values(const QString &key) const
    {
        QStringList out;
        for (const Param &p : params)
            if (p.name == key)
                for (const QString &v : p.value.split(',', Qt::SkipEmptyParts)) out << v.trimmed().toLower();
        return out;
    }
    QStringList types() const
    {
        QStringList t = values("TYPE");
        // vCard 2.1: bare words are types
        for (const Param &p : params)
            if (p.value.isEmpty() && !p.name.isEmpty()) t << p.name.toLower();
        return t;
    }
    QString param(const QString &key) const
    {
        for (const Param &p : params)
            if (p.name == key) return p.value;
        return {};
    }
};

QString unescape(const QString &s)
{
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const QChar c = s[++i];
            if (c == 'n' || c == 'N') out += '\n';
            else out += c;
        } else {
            out += s[i];
        }
    }
    return out;
}

// A structured value's parts (N, ADR, ORG), split on the ';' that aren't escaped
QStringList parts(const QString &s)
{
    QStringList out;
    QString cur;
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            cur += s[i];
            cur += s[++i];
        } else if (s[i] == ';') {
            out << unescape(cur);
            cur.clear();
        } else {
            cur += s[i];
        }
    }
    out << unescape(cur);
    return out;
}

QString escape(const QString &s, bool structured)
{
    QString out;
    for (const QChar c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else if (c == ',') out += "\\,";
        else if (c == ';' && structured) out += "\\;";
        else if (c == ';') out += "\\;";
        else out += c;
    }
    return out;
}

QByteArray decodeQuotedPrintable(const QByteArray &in)
{
    QByteArray out;
    for (int i = 0; i < in.size(); ++i) {
        if (in[i] == '=' && i + 2 < in.size()) {
            bool ok = false;
            const int v = in.mid(i + 1, 2).toInt(&ok, 16);
            if (ok) { out += char(v); i += 2; continue; }
        }
        out += in[i];
    }
    return out;
}

QString decodeText(const QByteArray &bytes, const QString &charset)
{
    if (charset.isEmpty() || charset.compare("utf-8", Qt::CaseInsensitive) == 0) return QString::fromUtf8(bytes);
    QStringDecoder dec(charset.toUtf8().constData());
    if (dec.isValid()) return dec.decode(bytes);
    return QString::fromLatin1(bytes);
}

// The file's lines, unfolded (and 2.1's quoted-printable soft breaks joined)
QList<QByteArray> unfold(const QByteArray &in)
{
    QByteArray s = in;
    if (s.startsWith("\xEF\xBB\xBF")) s.remove(0, 3);
    s.replace("\r\n", "\n");
    s.replace('\r', '\n');
    QList<QByteArray> lines;
    // Whether the last line says QUOTED-PRINTABLE, kept up to date by looking
    // only at what was just added (and the 15 bytes before it, for the word
    // cut by a join): upper-casing the whole growing line for every soft break
    // took minutes on a crafted card of "=" lines
    bool qp = false;
    auto added = [&](qsizetype n) {
        if (!qp) qp = lines.last().right(n + 15).toUpper().contains("QUOTED-PRINTABLE");
    };
    for (const QByteArray &raw : s.split('\n')) {
        if ((raw.startsWith(' ') || raw.startsWith('\t')) && !lines.isEmpty()) {
            lines.last() += raw.mid(1);
            added(raw.size() - 1);
            continue;
        }
        if (!lines.isEmpty() && qp && lines.last().endsWith('=')) {
            lines.last().chop(1);
            lines.last() += raw;
            added(raw.size());
            continue;
        }
        lines << raw;
        qp = false;
        added(raw.size());
    }
    return lines;
}

bool parseLine(const QByteArray &raw, Line *l)
{
    // The ':' that ends the name and parameters (not one inside a quoted parameter)
    int colon = -1;
    bool quoted = false;
    for (int i = 0; i < raw.size(); ++i) {
        if (raw[i] == '"') quoted = !quoted;
        else if (raw[i] == ':' && !quoted) { colon = i; break; }
    }
    if (colon <= 0) return false;
    const QString head = QString::fromUtf8(raw.left(colon));
    l->rawValue = raw.mid(colon + 1);
    QStringList bits;
    {
        QString cur;
        bool q = false;
        for (const QChar c : head) {
            if (c == '"') { q = !q; cur += c; }
            else if (c == ';' && !q) { bits << cur; cur.clear(); }
            else cur += c;
        }
        bits << cur;
    }
    QString name = bits.takeFirst().trimmed();
    const int dot = name.indexOf('.');
    if (dot > 0) { l->group = name.left(dot); name = name.mid(dot + 1); }
    l->name = name.toUpper();
    for (const QString &b : bits) {
        const int eq = b.indexOf('=');
        Param p;
        if (eq < 0) p.name = b.trimmed().toUpper();
        else {
            p.name = b.left(eq).trimmed().toUpper();
            p.value = b.mid(eq + 1).trimmed();
            if (p.value.startsWith('"') && p.value.endsWith('"') && p.value.size() >= 2) p.value = p.value.mid(1, p.value.size() - 2);
        }
        l->params << p;
    }
    QByteArray v = l->rawValue;
    const QString enc = l->param("ENCODING").toLower();
    bool qp = enc == "quoted-printable";
    for (const Param &p : l->params) if (p.name == "QUOTED-PRINTABLE") qp = true;
    if (qp) v = decodeQuotedPrintable(v);
    l->text = decodeText(v, l->param("CHARSET"));
    return true;
}

struct Card
{
    QList<Line> lines;   // between BEGIN and END
    QString version;
};

Card parseCard(const QByteArray &vcf)
{
    Card c;
    if (vcf.size() > kMaxCard) return c;
    bool in = false;
    for (const QByteArray &raw : unfold(vcf)) {
        if (raw.trimmed().isEmpty()) continue;
        Line l;
        if (!parseLine(raw, &l)) continue;
        if (l.name == "BEGIN" && l.text.trimmed().compare("VCARD", Qt::CaseInsensitive) == 0) { in = true; continue; }
        if (l.name == "END" && l.text.trimmed().compare("VCARD", Qt::CaseInsensitive) == 0) break;
        if (!in) continue;
        if (l.name == "VERSION") c.version = l.text.trimmed();
        c.lines << l;
        if (c.lines.size() > 2000) break;
    }
    return c;
}

// Apple's custom labels: item1.X-ABLabel:_$!<Mobile>!$_
QString appleLabel(const Card &c, const QString &group)
{
    if (group.isEmpty()) return {};
    for (const Line &l : c.lines)
        if (l.group == group && l.name == "X-ABLABEL") {
            QString s = unescape(l.text);
            static const QRegularExpression wrap(R"(^_\$!<(.*)>!\$_$)");
            const auto m = wrap.match(s);
            return (m.hasMatch() ? m.captured(1) : s).toLower();
        }
    return {};
}

QString labelFor(const Line &l, const Card &c, const QString &kind)
{
    const QString custom = appleLabel(c, l.group);
    if (!custom.isEmpty()) return custom;
    const QStringList t = l.types();
    if (kind == "phone") {
        if (t.contains("cell") || t.contains("mobile") || t.contains("iphone")) return QStringLiteral("mobile");
        if (t.contains("fax")) return QStringLiteral("fax");
    }
    if (t.contains("work")) return QStringLiteral("work");
    if (t.contains("home")) return QStringLiteral("home");
    if (kind == "phone" && t.contains("main")) return QStringLiteral("main");
    return QStringLiteral("other");
}

bool isPref(const Line &l)
{
    if (l.types().contains("pref")) return true;
    const QString p = l.param("PREF");
    return !p.isEmpty() && p.toInt() > 0;
}

QString addressText(const QString &value)
{
    // pobox;ext;street;locality;region;code;country
    QStringList p = parts(value);
    QStringList kept;
    for (int i = 0; i < p.size(); ++i) {
        const QString x = p[i].trimmed();
        if (!x.isEmpty()) kept << x;
    }
    return kept.join(", ");
}

QString birthdayOf(const Card &c)
{
    for (const Line &l : c.lines) {
        if (l.name != "BDAY") continue;
        QString v = l.text.trimmed();
        const bool omitYear = !l.param("X-APPLE-OMIT-YEAR").isEmpty();
        if (v.startsWith("--")) {
            v = v.mid(2).remove('-');
            if (v.size() >= 4) return "--" + v.left(2) + "-" + v.mid(2, 2);
            return {};
        }
        QString digits = v.left(10).remove('-');
        if (digits.size() < 8) return {};
        const QDate d = QDate::fromString(digits.left(8), "yyyyMMdd");
        if (!d.isValid()) return {};
        if (omitYear || d.year() == 1604) return d.toString("--MM-dd");
        return d.toString(Qt::ISODate);
    }
    return {};
}

QJsonObject toJson(const Card &c)
{
    QJsonObject o;
    QJsonArray emails, phones, addresses, urls, categories;
    for (const Line &l : c.lines) {
        const QString t = l.text;
        if (l.name == "UID") o["uid"] = unescape(t).trimmed();
        else if (l.name == "FN") o["name"] = unescape(t).trimmed();
        else if (l.name == "N") {
            const QStringList p = parts(t);
            o["family"] = p.value(0).trimmed();
            o["given"] = p.value(1).trimmed();
            o["middle"] = p.value(2).trimmed();
            o["prefix"] = p.value(3).trimmed();
            o["suffix"] = p.value(4).trimmed();
        } else if (l.name == "NICKNAME") o["nickname"] = unescape(t).trimmed();
        else if (l.name == "ORG") {
            const QStringList p = parts(t);
            o["org"] = p.value(0).trimmed();
            o["department"] = p.value(1).trimmed();
        } else if (l.name == "TITLE") o["title"] = unescape(t).trimmed();
        else if (l.name == "NOTE") o["note"] = unescape(t);
        else if (l.name == "EMAIL") {
            const QString v = unescape(t).trimmed();
            if (!v.isEmpty()) emails << QJsonObject{{"label", labelFor(l, c, "email")}, {"value", v}, {"pref", isPref(l)}};
        } else if (l.name == "TEL") {
            QString v = unescape(t).trimmed();
            if (v.startsWith("tel:", Qt::CaseInsensitive)) v = v.mid(4);
            if (!v.isEmpty()) phones << QJsonObject{{"label", labelFor(l, c, "phone")}, {"value", v}, {"pref", isPref(l)}};
        } else if (l.name == "ADR") {
            const QString v = addressText(t);
            if (!v.isEmpty()) addresses << QJsonObject{{"label", labelFor(l, c, "address")}, {"value", v}};
        } else if (l.name == "URL") {
            const QString v = unescape(t).trimmed();
            if (!v.isEmpty()) urls << QJsonObject{{"label", labelFor(l, c, "url")}, {"value", v}};
        } else if (l.name == "CATEGORIES") {
            for (const QString &x : unescape(t).split(',', Qt::SkipEmptyParts)) categories << x.trimmed();
        } else if (l.name == "PHOTO") {
            o["hasPhoto"] = true;
        }
    }
    o["emails"] = emails;
    o["phones"] = phones;
    o["addresses"] = addresses;
    o["urls"] = urls;
    o["categories"] = categories;
    o["birthday"] = birthdayOf(c);
    o["version"] = c.version.isEmpty() ? QStringLiteral("3.0") : c.version;
    if (!o.contains("hasPhoto")) o["hasPhoto"] = false;
    if (o.value("name").toString().isEmpty()) {
        QStringList n;
        for (const char *k : {"prefix", "given", "middle", "family", "suffix"})
            if (!o.value(k).toString().isEmpty()) n << o.value(k).toString();
        QString name = n.join(' ');
        if (name.isEmpty()) name = o.value("org").toString();
        if (name.isEmpty() && !emails.isEmpty()) name = emails.first().toObject().value("value").toString();
        o["name"] = name;
    }
    return o;
}

// ---- writing ----
QByteArray fold(const QByteArray &line)
{
    if (line.size() <= 75) return line + "\r\n";
    QByteArray out;
    int start = 0;
    bool first = true;
    while (start < line.size()) {
        int len = first ? 75 : 74;
        if (start + len >= line.size()) len = line.size() - start;
        else
            // not inside a UTF-8 character
            while (len > 1 && (uchar(line[start + len]) & 0xC0) == 0x80) --len;
        if (!first) out += ' ';
        out += line.mid(start, len) + "\r\n";
        start += len;
        first = false;
    }
    return out;
}

QByteArray typeParam(const QString &kind, const QString &label, bool pref, bool v4)
{
    QStringList t;
    const QString l = label.toLower();
    if (kind == "email" && !v4) t << "INTERNET";
    if (kind == "phone" && (l == "mobile" || l == "cell")) t << (v4 ? "cell" : "CELL");
    else if (kind == "phone" && l == "fax") t << (v4 ? "fax" : "FAX");
    else if (l == "work") t << (v4 ? "work" : "WORK");
    else if (l == "home") t << (v4 ? "home" : "HOME");
    else if (kind == "phone" && l == "main") t << (v4 ? "main" : "MAIN");
    if (pref && !v4) t << "PREF";
    QByteArray out;
    if (!t.isEmpty()) out = ";TYPE=" + t.join(',').toUtf8();
    if (pref && v4) out += ";PREF=1";
    return out;
}

QList<QByteArray> fieldLines(const QJsonObject &f, const QStringList &keys, bool v4)
{
    QList<QByteArray> out;
    auto has = [&](const char *k) { return keys.contains(QString::fromLatin1(k)); };
    if (has("name") || has("given") || has("family")) {
        QString fn = f.value("name").toString().trimmed();
        if (fn.isEmpty()) {
            QStringList n;
            for (const char *k : {"prefix", "given", "middle", "family", "suffix"})
                if (!f.value(k).toString().trimmed().isEmpty()) n << f.value(k).toString().trimmed();
            fn = n.join(' ');
            if (fn.isEmpty()) fn = f.value("org").toString().trimmed();
        }
        out << "FN:" + escape(fn, false).toUtf8();
        out << "N:" + QStringList{escape(f.value("family").toString(), true), escape(f.value("given").toString(), true),
                                  escape(f.value("middle").toString(), true), escape(f.value("prefix").toString(), true),
                                  escape(f.value("suffix").toString(), true)}.join(';').toUtf8();
    }
    if (has("nickname") && !f.value("nickname").toString().trimmed().isEmpty())
        out << "NICKNAME:" + escape(f.value("nickname").toString().trimmed(), false).toUtf8();
    if ((has("org") || has("department")) && !(f.value("org").toString() + f.value("department").toString()).trimmed().isEmpty())
        out << "ORG:" + escape(f.value("org").toString().trimmed(), true).toUtf8() + (f.value("department").toString().trimmed().isEmpty() ? QByteArray()
                                                                                                                                     : ";" + escape(f.value("department").toString().trimmed(), true).toUtf8());
    if (has("title") && !f.value("title").toString().trimmed().isEmpty()) out << "TITLE:" + escape(f.value("title").toString().trimmed(), false).toUtf8();
    if (has("emails"))
        for (const QJsonValue &v : f.value("emails").toArray()) {
            const QJsonObject e = v.toObject();
            const QString value = e.value("value").toString().trimmed();
            if (!value.isEmpty()) out << "EMAIL" + typeParam("email", e.value("label").toString(), e.value("pref").toBool(), v4) + ":" + escape(value, false).toUtf8();
        }
    if (has("phones"))
        for (const QJsonValue &v : f.value("phones").toArray()) {
            const QJsonObject e = v.toObject();
            const QString value = e.value("value").toString().trimmed();
            if (!value.isEmpty()) out << "TEL" + typeParam("phone", e.value("label").toString(), e.value("pref").toBool(), v4) + ":" + escape(value, false).toUtf8();
        }
    if (has("addresses"))
        for (const QJsonValue &v : f.value("addresses").toArray()) {
            const QJsonObject e = v.toObject();
            if (e.contains("line")) { out << e.value("line").toString().toUtf8(); continue; }   // kept as it was
            const QString value = e.value("value").toString().trimmed();
            if (value.isEmpty()) continue;
            out << "ADR" + typeParam("address", e.value("label").toString(), false, v4) + ":;;" + escape(value, true).toUtf8() + ";;;;";
        }
    if (has("urls"))
        for (const QJsonValue &v : f.value("urls").toArray()) {
            const QString value = v.toObject().value("value").toString().trimmed();
            if (!value.isEmpty()) out << "URL:" + value.toUtf8();
        }
    if (has("birthday")) {
        const QString b = f.value("birthday").toString().trimmed();
        if (b.startsWith("--") && b.size() >= 7) {
            if (v4) out << "BDAY:--" + b.mid(2, 2).toUtf8() + b.mid(5, 2).toUtf8();
            else out << "BDAY;X-APPLE-OMIT-YEAR=1604:1604-" + b.mid(2, 2).toUtf8() + "-" + b.mid(5, 2).toUtf8();
        } else if (QDate::fromString(b, Qt::ISODate).isValid()) {
            out << "BDAY:" + b.toUtf8();
        }
    }
    if (has("note") && !f.value("note").toString().trimmed().isEmpty()) out << "NOTE:" + escape(f.value("note").toString(), false).toUtf8();
    if (has("categories")) {
        QStringList c;
        for (const QJsonValue &v : f.value("categories").toArray()) if (!v.toString().trimmed().isEmpty()) c << escape(v.toString().trimmed(), false);
        if (!c.isEmpty()) out << "CATEGORIES:" + c.join(',').toUtf8();
    }
    return out;
}

QByteArray photoLine(const QByteArray &photo, bool v4)
{
    if (photo.isEmpty()) return {};
    const bool png = photo.startsWith("\x89PNG");
    if (v4) return "PHOTO:data:image/" + QByteArray(png ? "png" : "jpeg") + ";base64," + photo.toBase64();
    return "PHOTO;ENCODING=b;TYPE=" + QByteArray(png ? "PNG" : "JPEG") + ":" + photo.toBase64();
}

// The text of a line as written (group, name, parameters, raw value)
QByteArray lineText(const Line &l)
{
    QByteArray out;
    if (!l.group.isEmpty()) out += l.group.toUtf8() + ".";
    out += l.name.toUtf8();
    for (const Param &p : l.params) {
        out += ";" + p.name.toUtf8();
        if (!p.value.isEmpty()) {
            const bool needQuote = p.value.contains(':') || p.value.contains(';') || (p.value.contains(',') && p.name != "TYPE");
            out += "=" + (needQuote ? "\"" + p.value.toUtf8() + "\"" : p.value.toUtf8());
        }
    }
    out += ":" + l.rawValue;
    return out;
}

QStringList managedNames(const QStringList &keys)
{
    QStringList names;
    for (const QString &k : keys) {
        if (k == "name" || k == "given" || k == "family" || k == "middle" || k == "prefix" || k == "suffix") names << "FN" << "N";
        else if (k == "nickname") names << "NICKNAME";
        else if (k == "org" || k == "department") names << "ORG";
        else if (k == "title") names << "TITLE";
        else if (k == "note") names << "NOTE";
        else if (k == "birthday") names << "BDAY";
        else if (k == "emails") names << "EMAIL";
        else if (k == "phones") names << "TEL";
        else if (k == "addresses") names << "ADR" << "LABEL";
        else if (k == "urls") names << "URL";
        else if (k == "categories") names << "CATEGORIES";
    }
    return names;
}

QByteArray write(const Card &c, const QList<QByteArray> &extra, const QString &version)
{
    QByteArray out = "BEGIN:VCARD\r\n";
    out += fold("VERSION:" + version.toUtf8());
    for (const Line &l : c.lines) {
        if (l.name == "VERSION" || l.name == "BEGIN" || l.name == "END") continue;
        out += fold(lineText(l));
    }
    for (const QByteArray &x : extra) out += fold(x);
    out += "END:VCARD\r\n";
    return out;
}

void removeLines(Card &c, const QStringList &names)
{
    QSet<QString> emptiedGroups;
    for (int i = c.lines.size() - 1; i >= 0; --i)
        if (names.contains(c.lines[i].name)) {
            if (!c.lines[i].group.isEmpty()) emptiedGroups.insert(c.lines[i].group);
            c.lines.removeAt(i);
        }
    // Labels left alone in their group (Apple's item1.X-ABLabel) go too
    for (const QString &g : emptiedGroups) {
        bool other = false;
        for (const Line &l : c.lines)
            if (l.group == g && l.name != "X-ABLABEL") other = true;
        if (!other)
            for (int i = c.lines.size() - 1; i >= 0; --i)
                if (c.lines[i].group == g) c.lines.removeAt(i);
    }
}

void setRev(Card &c, QList<QByteArray> &extra)
{
    removeLines(c, {"REV"});
    extra << "REV:" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd'T'HHmmss'Z'").toUtf8();
}

// ---- CSV ----
QList<QStringList> csvRows(const QString &text, QChar sep)
{
    QList<QStringList> rows;
    QStringList row;
    QString cur;
    bool quoted = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') { cur += '"'; ++i; }
                else quoted = false;
            } else cur += c;
        } else if (c == '"') {
            quoted = true;
        } else if (c == sep) {
            row << cur; cur.clear();
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            row << cur; cur.clear();
            if (!(row.size() == 1 && row.first().isEmpty())) rows << row;
            row.clear();
            if (rows.size() > kMaxCards + 1) break;
        } else cur += c;
    }
    if (!cur.isEmpty() || !row.isEmpty()) { row << cur; rows << row; }
    return rows;
}

QString csvField(const QString &s)
{
    if (s.contains(',') || s.contains('"') || s.contains('\n')) return '"' + QString(s).replace("\"", "\"\"") + '"';
    return s;
}

QString labelWord(const QString &raw)
{
    const QString l = raw.toLower().remove('*').trimmed();
    if (l.contains("mobile") || l.contains("cell")) return QStringLiteral("mobile");
    if (l.contains("work") || l.contains("business")) return QStringLiteral("work");
    if (l.contains("home")) return QStringLiteral("home");
    if (l.contains("fax")) return QStringLiteral("fax");
    if (l.contains("main")) return QStringLiteral("main");
    return QStringLiteral("other");
}
}

// =================================================================================================

QJsonObject read(const QByteArray &vcf)
{
    const Card c = parseCard(vcf);
    if (c.lines.isEmpty()) return {};
    return toJson(c);
}

QByteArray photoOf(const QByteArray &vcf)
{
    const Card c = parseCard(vcf);
    for (const Line &l : c.lines) {
        if (l.name != "PHOTO") continue;
        QByteArray v = l.rawValue.trimmed();
        if (v.startsWith("data:")) {
            const int comma = v.indexOf(',');
            if (comma < 0 || !v.left(comma).contains("base64")) return {};
            return QByteArray::fromBase64(v.mid(comma + 1));
        }
        const QString enc = l.param("ENCODING").toLower();
        bool b64 = enc == "b" || enc == "base64";
        for (const Param &p : l.params) if (p.name == "BASE64") b64 = true;
        if (b64) return QByteArray::fromBase64(v);
        return {};   // a link: never fetched
    }
    return {};
}

QList<QByteArray> split(const QByteArray &file)
{
    QList<QByteArray> out;
    const QByteArray upper = file.toUpper();
    int at = 0;
    while (out.size() < kMaxCards) {
        const int b = upper.indexOf("BEGIN:VCARD", at);
        if (b < 0) break;
        const int e = upper.indexOf("END:VCARD", b);
        if (e < 0) break;
        // Cards inside cards (AGENT, rare) are left whole
        out << file.mid(b, e + 9 - b) + "\r\n";
        at = e + 9;
    }
    return out;
}

QByteArray make(const QJsonObject &fields, const QByteArray &photo, const QString &version, QString *uid)
{
    const bool v4 = version.startsWith('4');
    QString id = fields.value("uid").toString().trimmed();
    if (id.isEmpty()) id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (uid) *uid = id;
    Card c;
    QList<QByteArray> lines;
    lines << "PRODID:-//Zirah//Zirah Contacts 1.0//EN";
    lines << "UID:" + id.toUtf8();
    QStringList keys{"name", "nickname", "org", "title", "emails", "phones", "addresses", "urls", "birthday", "note", "categories"};
    lines += fieldLines(fields, keys, v4);
    if (!photo.isEmpty()) lines << photoLine(photo, v4);
    setRev(c, lines);
    return write(c, lines, v4 ? "4.0" : "3.0");
}

QByteArray edit(const QByteArray &vcf, const QJsonObject &fields, const QByteArray &photo, bool setPhoto)
{
    Card c = parseCard(vcf);
    if (c.lines.isEmpty()) return {};
    const QString version = c.version.isEmpty() ? QStringLiteral("3.0") : c.version;
    const bool v4 = version.startsWith('4');
    QStringList keys = fields.keys();
    keys.removeAll("uid");
    // Addresses whose words didn't change keep their own line (every part as it was)
    QJsonObject f = fields;
    if (fields.contains("addresses")) {
        QJsonArray addresses;
        QHash<QString, QByteArray> asWritten;
        for (const Line &l : c.lines)
            if (l.name == "ADR") asWritten.insert(addressText(l.text) + "|" + labelFor(l, c, "address"), lineText(l));
        for (const QJsonValue &v : fields.value("addresses").toArray()) {
            QJsonObject a = v.toObject();
            const QString key = a.value("value").toString().trimmed() + "|" + a.value("label").toString();
            if (asWritten.contains(key)) a["line"] = QString::fromUtf8(asWritten.value(key));
            addresses << a;
        }
        f["addresses"] = addresses;
    }
    QStringList names = managedNames(keys);
    if (setPhoto) names << "PHOTO";
    removeLines(c, names);
    QList<QByteArray> extra = fieldLines(f, keys, v4);
    if (setPhoto && !photo.isEmpty()) extra << photoLine(photo, v4);
    setRev(c, extra);
    return write(c, extra, version);
}

QByteArray convert(const QByteArray &vcf, const QString &version, bool withPhoto)
{
    const QJsonObject o = read(vcf);
    if (o.isEmpty()) return {};
    QString uid;
    QJsonObject f = o;
    return make(f, withPhoto ? photoOf(vcf) : QByteArray(), version, &uid);
}

QString uidOf(const QByteArray &vcf)
{
    const Card c = parseCard(vcf);
    for (const Line &l : c.lines)
        if (l.name == "UID") return unescape(l.text).trimmed();
    return {};
}

QString sortKey(const QJsonObject &card)
{
    const QString family = card.value("family").toString().trimmed();
    const QString given = card.value("given").toString().trimmed();
    QString k = family.isEmpty() && given.isEmpty() ? card.value("name").toString() : (given + " " + family).trimmed();
    return k.toLower();
}

QStringList matchKeys(const QJsonObject &card)
{
    QStringList out;
    for (const QJsonValue &v : card.value("emails").toArray()) {
        const QString e = v.toObject().value("value").toString().trimmed().toLower();
        if (!e.isEmpty()) out << "e:" + e;
    }
    for (const QJsonValue &v : card.value("phones").toArray()) {
        QString d = v.toObject().value("value").toString();
        d.remove(QRegularExpression("[^0-9]"));
        if (d.size() >= 7) out << "p:" + d.right(9);
    }
    return out;
}

QString initials(const QJsonObject &card)
{
    const QString given = card.value("given").toString().trimmed();
    const QString family = card.value("family").toString().trimmed();
    if (!given.isEmpty() || !family.isEmpty()) return (given.left(1) + family.left(1)).toUpper();
    const QStringList words = card.value("name").toString().split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return QStringLiteral("?");
    return (words.first().left(1) + (words.size() > 1 ? words.last().left(1) : QString())).toUpper();
}

QList<QJsonObject> fromCsv(const QByteArray &csv, QString *error)
{
    QList<QJsonObject> out;
    QByteArray bytes = csv;
    QString text;
    if (bytes.startsWith("\xFF\xFE") || bytes.startsWith("\xFE\xFF")) {
        QStringDecoder d(QStringDecoder::Utf16);
        text = d.decode(bytes);
    } else {
        if (bytes.startsWith("\xEF\xBB\xBF")) bytes.remove(0, 3);
        QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
        text = utf8.decode(bytes);
        if (utf8.hasError()) {
            QStringDecoder w("windows-1252");
            text = w.isValid() ? w.decode(bytes) : QString::fromLatin1(bytes);
        }
    }
    const QString firstLine = text.section('\n', 0, 0);
    const QChar sep = firstLine.count(';') > firstLine.count(',') ? ';' : firstLine.count('\t') > firstLine.count(',') ? '\t' : ',';
    const QList<QStringList> rows = csvRows(text, sep);
    if (rows.size() < 2) {
        if (error) *error = QObject::tr("This file has no people in it.");
        return out;
    }
    QStringList head;
    for (const QString &h : rows.first()) head << h.trimmed().toLower();
    auto col = [&](const QStringList &names) {
        for (const QString &n : names) {
            const int i = head.indexOf(n);
            if (i >= 0) return i;
        }
        return -1;
    };
    const int cFirst = col({"first name", "given name", "firstname"}), cLast = col({"last name", "family name", "surname", "lastname"});
    const int cMiddle = col({"middle name", "additional name"}), cName = col({"name", "display name", "full name"});
    const int cNick = col({"nickname"}), cOrg = col({"organization name", "organization 1 - name", "company"});
    const int cTitle = col({"organization title", "organization 1 - title", "job title"}), cDept = col({"organization department", "department"});
    const int cBday = col({"birthday"}), cNote = col({"notes", "note"}), cPrefix = col({"name prefix", "title"}), cSuffix = col({"name suffix", "suffix"});
    const int cLabels = col({"labels", "group membership", "categories"});
    // Outlook's fixed columns
    const QList<QPair<QString, QString>> outlookPhones{{"mobile phone", "mobile"}, {"home phone", "home"}, {"business phone", "work"},
                                                       {"other phone", "other"}, {"primary phone", "main"}, {"business fax", "fax"}};
    const QList<QPair<QString, QString>> outlookMail{{"e-mail address", "other"}, {"e-mail 2 address", "other"}, {"e-mail 3 address", "other"}};
    if (cFirst < 0 && cLast < 0 && cName < 0 && col({"e-mail address", "e-mail 1 - value", "email"}) < 0) {
        if (error) *error = QObject::tr("This doesn't look like contacts: there's no name or e-mail column.");
        return out;
    }
    for (int r = 1; r < rows.size() && out.size() < kMaxCards; ++r) {
        const QStringList &row = rows[r];
        auto at = [&](int i) { return i >= 0 && i < row.size() ? row[i].trimmed() : QString(); };
        QJsonObject f;
        f["given"] = at(cFirst);
        f["family"] = at(cLast);
        f["middle"] = at(cMiddle);
        f["nickname"] = at(cNick);
        f["org"] = at(cOrg);
        f["department"] = at(cDept);
        f["note"] = at(cNote);
        if (cPrefix >= 0 && head[cPrefix] == "name prefix") f["prefix"] = at(cPrefix);
        if (cSuffix >= 0) f["suffix"] = at(cSuffix);
        if (cTitle >= 0 && head[cTitle] != "title") f["title"] = at(cTitle);
        if (cName >= 0) f["name"] = at(cName);
        QJsonArray emails, phones, addresses, urls, cats;
        for (int i = 0; i < head.size(); ++i) {
            const QString h = head[i];
            static const QRegularExpression numbered(R"(^(e-mail|email|phone|address|website) (\d+) - (value|formatted|type|label)$)");
            const auto m = numbered.match(h);
            if (m.hasMatch() && (m.captured(3) == "value" || m.captured(3) == "formatted")) {
                const QString kind = m.captured(1);
                const QString labelHead = kind + " " + m.captured(2) + " - ";
                const int li = qMax(head.indexOf(labelHead + "label"), head.indexOf(labelHead + "type"));
                const QString label = labelWord(at(li));
                // Google puts several in one cell, " ::: " between them
                for (const QString &v : at(i).split(" ::: ", Qt::SkipEmptyParts)) {
                    if (kind == "e-mail" || kind == "email") emails << QJsonObject{{"label", label}, {"value", v.trimmed()}};
                    else if (kind == "phone") phones << QJsonObject{{"label", label}, {"value", v.trimmed()}};
                    else if (kind == "address") addresses << QJsonObject{{"label", label}, {"value", QString(v).replace('\n', ", ").trimmed()}};
                    else urls << QJsonObject{{"label", label}, {"value", v.trimmed()}};
                }
            }
        }
        for (const auto &p : outlookMail) if (!at(head.indexOf(p.first)).isEmpty()) emails << QJsonObject{{"label", p.second}, {"value", at(head.indexOf(p.first))}};
        for (const auto &p : outlookPhones) if (!at(head.indexOf(p.first)).isEmpty()) phones << QJsonObject{{"label", p.second}, {"value", at(head.indexOf(p.first))}};
        if (head.contains("email") && !at(head.indexOf("email")).isEmpty()) emails << QJsonObject{{"label", "other"}, {"value", at(head.indexOf("email"))}};
        for (const QString &kind : {QStringLiteral("home"), QStringLiteral("business")}) {
            QStringList a;
            for (const QString &part : {QStringLiteral(" street"), QStringLiteral(" city"), QStringLiteral(" state"), QStringLiteral(" postal code"), QStringLiteral(" country/region")})
                if (!at(head.indexOf(kind + part)).isEmpty()) a << at(head.indexOf(kind + part));
            if (!a.isEmpty()) addresses << QJsonObject{{"label", kind == "home" ? "home" : "work"}, {"value", a.join(", ")}};
        }
        if (!at(head.indexOf("web page")).isEmpty()) urls << QJsonObject{{"label", "other"}, {"value", at(head.indexOf("web page"))}};
        for (const QString &c : at(cLabels).split(" ::: ", Qt::SkipEmptyParts)) {
            const QString x = c.trimmed().remove('*').trimmed();
            if (!x.isEmpty() && !x.startsWith("myContacts", Qt::CaseInsensitive)) cats << x;
        }
        f["emails"] = emails;
        f["phones"] = phones;
        f["addresses"] = addresses;
        f["urls"] = urls;
        f["categories"] = cats;
        const QString b = at(cBday);
        if (!b.isEmpty()) {
            QDate d = QDate::fromString(b, Qt::ISODate);
            if (!d.isValid()) d = QDate::fromString(b, "d/M/yyyy");
            if (!d.isValid()) d = QDate::fromString(b, "M/d/yyyy");
            if (d.isValid()) f["birthday"] = d.toString(Qt::ISODate);
            else if (b.startsWith("--")) f["birthday"] = b;
        }
        const bool named = !(f.value("given").toString() + f.value("family").toString() + f.value("name").toString() + f.value("org").toString()).isEmpty();
        f["named"] = named;
        if (!named && emails.isEmpty() && phones.isEmpty()) continue;
        out << f;
    }
    return out;
}

QByteArray toCsv(const QList<QJsonObject> &cards)
{
    QStringList head{"First Name", "Middle Name", "Last Name", "Nickname", "Organization Name", "Organization Title", "Birthday", "Notes"};
    int maxE = 1, maxP = 1, maxA = 1;
    for (const QJsonObject &c : cards) {
        maxE = qMax(maxE, int(c.value("emails").toArray().size()));
        maxP = qMax(maxP, int(c.value("phones").toArray().size()));
        maxA = qMax(maxA, int(c.value("addresses").toArray().size()));
    }
    for (int i = 1; i <= maxE; ++i) head << QString("E-mail %1 - Label").arg(i) << QString("E-mail %1 - Value").arg(i);
    for (int i = 1; i <= maxP; ++i) head << QString("Phone %1 - Label").arg(i) << QString("Phone %1 - Value").arg(i);
    for (int i = 1; i <= maxA; ++i) head << QString("Address %1 - Label").arg(i) << QString("Address %1 - Formatted").arg(i);
    QString out = head.join(',') + "\r\n";
    auto label = [](const QString &l) { return l.isEmpty() ? QString() : l.left(1).toUpper() + l.mid(1); };
    for (const QJsonObject &c : cards) {
        QStringList row{c.value("given").toString(), c.value("middle").toString(), c.value("family").toString(), c.value("nickname").toString(),
                        c.value("org").toString(), c.value("title").toString(), c.value("birthday").toString(), c.value("note").toString()};
        const QJsonArray e = c.value("emails").toArray(), p = c.value("phones").toArray(), a = c.value("addresses").toArray();
        for (int i = 0; i < maxE; ++i) row << label(e.at(i).toObject().value("label").toString()) << e.at(i).toObject().value("value").toString();
        for (int i = 0; i < maxP; ++i) row << label(p.at(i).toObject().value("label").toString()) << p.at(i).toObject().value("value").toString();
        for (int i = 0; i < maxA; ++i) row << label(a.at(i).toObject().value("label").toString()) << a.at(i).toObject().value("value").toString();
        QStringList cells;
        for (const QString &s : row) cells << csvField(s);
        out += cells.join(',') + "\r\n";
    }
    return out.toUtf8();
}
}
