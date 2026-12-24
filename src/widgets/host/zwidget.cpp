#include "zwidget.h"

#include <rules.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringDecoder>

namespace zirah::zwidget {

namespace {

QString tr(const char *s) { return QCoreApplication::translate("Widgets", s); }

// A string literal starting at text[i] (" or '); its end in *end, its value
QString literal(const QString &text, qsizetype i, qsizetype *end)
{
    const QChar quote = text.at(i);
    QString out;
    for (qsizetype j = i + 1; j < text.size(); ++j) {
        const QChar c = text.at(j);
        if (c == u'\\' && j + 1 < text.size()) {
            const QChar e = text.at(++j);
            out += e == u'n' ? QChar(u'\n') : e == u't' ? QChar(u'\t') : e;
            continue;
        }
        if (c == quote) {
            *end = j + 1;
            return out;
        }
        if (c == u'\n') break;
        out += c;
    }
    *end = -1;
    return {};
}

// What follows `name:` at depth 1 of the root object: the position after the colon, or -1
qsizetype rootProperty(const QString &text, const QString &name)
{
    const QRegularExpression re(QStringLiteral("\\G%1\\s*:\\s*").arg(QRegularExpression::escape(name)));
    int depth = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == u'"' || c == u'\'' || c == u'`') {
            qsizetype end;
            literal(text, i, &end);
            if (end < 0) return -1;
            i = end - 1;
            continue;
        }
        if (c == u'{') ++depth;
        else if (c == u'}') {
            if (--depth <= 0) return -1;   // the root ended
        } else if (depth == 1 && c.isLetter() && (i == 0 || !(text.at(i - 1).isLetterOrNumber() || text.at(i - 1) == u'_' || text.at(i - 1) == u'.'))) {
            const auto m = re.match(text, i, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
            if (m.hasMatch()) return m.capturedEnd();
        }
    }
    return -1;
}

// A list of string literals at pos ("[ "a", 'b' ]"); nothing if it's anything else
QStringList stringList(const QString &text, qsizetype pos)
{
    if (pos < 0 || pos >= text.size() || text.at(pos) != u'[') return {};
    QStringList out;
    bool wantValue = true;
    for (qsizetype i = pos + 1; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c.isSpace()) continue;
        if (c == u']') return out;
        if (wantValue && (c == u'"' || c == u'\'')) {
            qsizetype end;
            const QString v = literal(text, i, &end);
            if (end < 0) return {};
            out << v;
            i = end - 1;
            wantValue = false;
            continue;
        }
        if (!wantValue && c == u',') {
            wantValue = true;
            continue;
        }
        return {};   // an expression: can't be read, so nothing
    }
    return {};
}

bool printable(QChar c)
{
    const char16_t u = c.unicode();
    if (u < 0x20 || (u >= 0x7f && u < 0xa0)) return false;
    // direction-changing and invisible marks
    if ((u >= 0x200b && u <= 0x200f) || (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069) || u == 0x061c || u == 0xfeff)
        return false;
    return true;
}

QString cleanText(const QString &s, int max)
{
    QString out;
    for (QChar c : s.simplified())
        if (printable(c)) out += c;
    out = out.simplified();
    if (out.size() > max) out = out.left(max - 1).trimmed() + QChar(0x2026);
    return out;
}

void addUnique(QStringList &to, const QStringList &from) { for (const QString &s : from) if (!to.contains(s)) to << s; }

Lists clean(const QStringList &reads, const QStringList &online, const QStringList &keys = {})
{
    Lists l;
    for (const QString &r : knownReads())
        if (reads.contains(r)) l.reads << r;
    for (const QString &h : online) {
        const QString host = h.trimmed().toLower();
        if (isHost(host) && !l.online.contains(host) && l.online.size() < 8) l.online << host;
    }
    QStringList texts;
    for (const QString &k : keys) texts << k.left(400);
    l.keys = zirah::widgetnet::keyTexts(zirah::widgetnet::parseKeys(texts, l.online));
    return l;
}

bool validUtf8(const QByteArray &b)
{
    QStringDecoder d(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    (void)QString(d(b));
    return !d.hasError();
}

} // namespace

const QStringList &knownReads()
{
    static const QStringList list{QStringLiteral("battery"), QStringLiteral("computer"), QStringLiteral("weather"), QStringLiteral("calendar")};
    return list;
}

bool isHost(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^(?=.{4,253}$)([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z]([a-z0-9-]{0,61}[a-z0-9])?$"));
    return re.match(name).hasMatch();
}

QString withoutComments(const QString &qml)
{
    QString out;
    out.reserve(qml.size());
    for (qsizetype i = 0; i < qml.size(); ++i) {
        const QChar c = qml.at(i);
        if (c == u'"' || c == u'\'' || c == u'`') {
            qsizetype end;
            literal(qml, i, &end);
            if (end < 0) end = qml.size();
            out += QStringView(qml).mid(i, end - i);
            i = end - 1;
            continue;
        }
        if (c == u'/' && i + 1 < qml.size() && qml.at(i + 1) == u'/') {
            while (i < qml.size() && qml.at(i) != u'\n') ++i;
            if (i < qml.size()) out += u'\n';
            continue;
        }
        if (c == u'/' && i + 1 < qml.size() && qml.at(i + 1) == u'*') {
            const qsizetype end = qml.indexOf(QStringLiteral("*/"), i + 2);
            i = end < 0 ? qml.size() : end + 1;
            out += u' ';
            continue;
        }
        out += c;
    }
    return out;
}

Lists scan(const QString &qml)
{
    const QString text = withoutComments(qml);
    return clean(stringList(text, rootProperty(text, QStringLiteral("reads"))),
                 stringList(text, rootProperty(text, QStringLiteral("online"))),
                 stringList(text, rootProperty(text, QStringLiteral("keys"))));
}

QString title(const QString &qml)
{
    const QString text = withoutComments(qml);
    qsizetype pos = rootProperty(text, QStringLiteral("title"));
    if (pos < 0) return {};
    // (qsTranslate first: "qsTr" would take its start)
    static const QRegularExpression tr(QStringLiteral("\\G(?:qsTranslate\\s*\\(\\s*(?:\"[^\"]*\"|'[^']*')\\s*,|qsTr\\s*\\()?\\s*"));
    if (const auto m = tr.match(text, pos, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption); m.hasMatch())
        pos = m.capturedEnd();
    if (pos >= text.size() || (text.at(pos) != u'"' && text.at(pos) != u'\'')) return {};
    qsizetype end;
    return cleanText(literal(text, pos, &end), 60);
}

bool hasBarItem(const QString &qml)
{
    static const QRegularExpression re(QStringLiteral("\\bBarItem\\s*\\{"));
    return re.match(withoutComments(qml)).hasMatch();
}

bool hasTile(const QString &qml)
{
    static const QRegularExpression re(QStringLiteral("\\bQuickTile\\s*\\{"));
    return re.match(withoutComments(qml)).hasMatch();
}

QString folderName(const QString &title)
{
    QString out;
    for (QChar c : title.normalized(QString::NormalizationForm_KD).toLower()) {
        if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9')) out += c;
        else if (c.category() == QChar::Mark_NonSpacing) continue;   // é → e
        else if (!out.isEmpty() && !out.endsWith(u'-')) out += u'-';
    }
    while (out.endsWith(u'-')) out.chop(1);
    out = out.left(40);
    while (out.endsWith(u'-')) out.chop(1);
    return out.isEmpty() ? QStringLiteral("widget") : out;
}

bool isFolderName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,39})$"));
    return re.match(name).hasMatch() && name.size() <= 40;
}

bool isFileName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]{1,64}$"));
    return re.match(name).hasMatch() && name != QLatin1String(".") && name != QLatin1String("..");
}

bool read(const QByteArray &bytes, Package *out, QString *why)
{
    auto no = [why](const char *s) { if (why) *why = tr(s); return false; };
    if (bytes.size() > MaxFileBytes) return no("This widget file is bigger than 4 MB.");
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return no("This isn’t a widget file.");
    const QJsonObject o = doc.object();
    const int version = o.value(QStringLiteral("zwidget")).toInt(0);
    if (version > 1) return no("This widget file is from a newer Zirah.");
    if (version != 1) return no("This isn’t a widget file.");
    const QJsonObject files = o.value(QStringLiteral("files")).toObject();
    if (files.size() > MaxFiles) return no("This widget file has more than 32 files in it.");
    Package p;
    for (auto it = files.begin(); it != files.end(); ++it) {
        if (!isFileName(it.key()) || !it.value().isString()) return no("This widget file has a file in it with a name Zirah doesn’t take.");
        const QString v = it.value().toString();
        QByteArray data;
        if (v.startsWith(QLatin1String("base64:"))) {
            const auto r = QByteArray::fromBase64Encoding(v.mid(7).toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            if (!r) return no("This widget file is damaged.");
            data = *r;
        } else {
            data = v.toUtf8();
        }
        p.files.insert(it.key(), data);
    }
    const QByteArray qml = p.files.value(QStringLiteral("widget.qml"));
    if (qml.isEmpty() || !validUtf8(qml)) return no("This widget file has no widget in it.");
    const QString source = QString::fromUtf8(qml);
    p.title = cleanText(o.value(QStringLiteral("title")).toString(), 60);
    if (p.title.isEmpty()) p.title = title(source);
    if (p.title.isEmpty()) p.title = tr("A widget");
    auto strings = [&o](const char *key) {
        QStringList l;
        for (const QJsonValue &v : o.value(QLatin1String(key)).toArray()) l << v.toString();
        return l;
    };
    // What it says and what its code asks for, both: the card shows all it would be allowed
    const Lists said = clean(strings("reads"), strings("online"), strings("keys"));
    const Lists asked = scan(source);
    QStringList reads = said.reads, online = said.online, keys = said.keys;
    addUnique(reads, asked.reads);
    addUnique(online, asked.online);
    addUnique(keys, asked.keys);
    const Lists both = clean(reads, online, keys);
    p.reads = both.reads;
    p.online = both.online;
    p.keys = both.keys;
    *out = p;
    return true;
}

bool readFile(const QString &path, Package *out, QString *why)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (why) *why = tr("Zirah can’t open this file.");
        return false;
    }
    if (f.size() > MaxFileBytes) {
        if (why) *why = tr("This widget file is bigger than 4 MB.");
        return false;
    }
    return read(f.read(MaxFileBytes + 1), out, why);
}

bool unpack(const Package &p, const QString &dir, QString *why)
{
    QDir d(dir);
    if (d.exists() && !d.removeRecursively()) {
        if (why) *why = tr("Zirah couldn’t make room for the widget.");
        return false;
    }
    if (!QDir().mkpath(dir)) {
        if (why) *why = tr("Zirah couldn’t make room for the widget.");
        return false;
    }
    for (auto it = p.files.begin(); it != p.files.end(); ++it) {
        if (!isFileName(it.key())) continue;
        QSaveFile f(d.filePath(it.key()));
        if (!f.open(QIODevice::WriteOnly) || f.write(it.value()) != it.value().size() || !f.commit()) {
            if (why) *why = tr("Zirah couldn’t save the widget.");
            d.removeRecursively();
            return false;
        }
        QFile::setPermissions(d.filePath(it.key()), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    }
    return true;
}

QByteArray pack(const QString &dir, QString *why)
{
    auto no = [why](const char *s) { if (why) *why = tr(s); return QByteArray(); };
    const QDir d(dir);
    const QFileInfoList list = d.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
    if (list.size() > MaxFiles) return no("A widget can have at most 32 files.");
    QJsonObject files;
    qint64 total = 0;
    QString source;
    static const QStringList textKinds{QStringLiteral("qml"), QStringLiteral("js"), QStringLiteral("json"), QStringLiteral("txt"),
                                       QStringLiteral("md"), QStringLiteral("svg"), QStringLiteral("csv")};
    for (const QFileInfo &fi : list) {
        if (!isFileName(fi.fileName()) || fi.isSymLink()) continue;
        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray data = f.read(MaxFileBytes + 1);
        total += data.size();
        if (total > MaxFileBytes) return no("A widget file can be at most 4 MB.");
        if (textKinds.contains(fi.suffix().toLower()) && validUtf8(data)) files.insert(fi.fileName(), QString::fromUtf8(data));
        else files.insert(fi.fileName(), QStringLiteral("base64:") + QString::fromLatin1(data.toBase64()));
        if (fi.fileName() == QLatin1String("widget.qml")) source = QString::fromUtf8(data);
    }
    if (source.isEmpty()) return no("There’s no widget.qml in it.");
    const Lists l = scan(source);
    QString name = title(source);
    if (name.isEmpty()) name = d.dirName();
    QJsonObject o{{QStringLiteral("zwidget"), 1}, {QStringLiteral("title"), name},
                  {QStringLiteral("reads"), QJsonArray::fromStringList(l.reads)},
                  {QStringLiteral("online"), QJsonArray::fromStringList(l.online)},
                  {QStringLiteral("files"), files}};
    // (the keys it asks for, never a key: the person's own stays in their keyring)
    if (!l.keys.isEmpty()) o.insert(QStringLiteral("keys"), QJsonArray::fromStringList(l.keys));
    const QByteArray out = QJsonDocument(o).toJson(QJsonDocument::Indented);
    if (out.size() > MaxFileBytes) return no("A widget file can be at most 4 MB.");
    return out;
}

} // namespace zirah::zwidget
