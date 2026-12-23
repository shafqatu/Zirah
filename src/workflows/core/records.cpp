// Runs as records, the run folders, and the small helpers both the runner and
// the app need (folders, names, the files a starter without files uses).
#include "run.h"

#include "catalog.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>

namespace wf
{
namespace
{
std::function<QVariant(const Item &, const QString &)> &lookup()
{
    static std::function<QVariant(const Item &, const QString &)> f;
    return f;
}

QString sizeWords(qint64 b)
{
    if (b < 1024) return QStringLiteral("%1 bytes").arg(b);
    if (b < 1024 * 1024) return QStringLiteral("%1 KB").arg(qRound(b / 1024.0));
    if (b < qint64(1024) * 1024 * 1024) return QStringLiteral("%1 MB").arg(QString::number(b / 1048576.0, 'f', 1));
    return QStringLiteral("%1 GB").arg(QString::number(b / 1073741824.0, 'f', 1));
}

// A date or a time in a detail: as it is, or in a format ("yyyy", "MMMM")
QString dated(const QVariant &v, const QString &format, const QString &plain)
{
    QDateTime t;
    if (v.typeId() == QMetaType::QDateTime) t = v.toDateTime();
    else if (v.typeId() == QMetaType::QDate) t = v.toDate().startOfDay();
    else t = QDateTime::fromString(v.toString(), Qt::ISODate);
    if (!t.isValid()) return v.toString();
    return QLocale().toString(t, format.isEmpty() ? plain : format);
}
} // namespace

void setDetailLookup(std::function<QVariant(const Item &, const QString &)> f) { lookup() = std::move(f); }

QJsonObject Item::toJson() const
{
    QJsonObject o{{"path", path}, {"stem", stem}, {"original", original}};
    if (hasText) o.insert("text", text);
    if (!details.isEmpty()) o.insert("details", QJsonObject::fromVariantMap(details));
    return o;
}

Item Item::fromJson(const QJsonObject &o)
{
    Item i{o.value("path").toString(), o.value("stem").toString(), o.value("original").toBool(), {}, false, {}};
    if (o.contains("text")) { i.text = o.value("text").toString(); i.hasText = true; }
    i.details = o.value("details").toObject().toVariantMap();
    return i;
}

Item Item::ofText(const QString &text, const QString &stem)
{
    Item i;
    i.text = text;
    i.hasText = true;
    i.stem = stem.isEmpty() ? QStringLiteral("Text") : stem;
    return i;
}

Item Item::go()
{
    Item i;
    i.stem = QStringLiteral("Run");
    return i;
}

QString kindOfItem(const Item &item)
{
    if (item.hasText) return QStringLiteral("text");
    if (item.isGo()) return QStringLiteral("go");
    return kindOfFile(item.path);
}

QString itemLabel(const Item &item)
{
    if (item.hasText) {
        const QString t = item.text.simplified();
        return t.isEmpty() ? QStringLiteral("(no text)") : u'“' + (t.size() > 40 ? t.left(39) + u'…' : t) + u'”';
    }
    if (item.isGo()) return QStringLiteral("once");
    return QFileInfo(item.path).fileName();
}

QString textOf(const Item &item, qint64 max)
{
    if (item.hasText) return item.text.left(int(qMin<qint64>(max, 1 << 30)));
    if (item.isGo() || kindOfFile(item.path) == QLatin1String("folders")) return {};
    QFile f(item.path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(max));
}

QString fillDetails(const QString &text, const Item &item, int n, int total, bool forPath)
{
    if (!text.contains(u'{')) return text;
    static const QRegularExpression re(QStringLiteral("\\{([A-Za-z][A-Za-z0-9_.]{0,31})(?::([^{}]{1,24}))?\\}"));
    const QFileInfo fi(item.path);
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString key = m.captured(1), format = m.captured(2);
        QString v;
        bool known = true;
        if (key == QLatin1String("n")) v = QString::number(n).rightJustified(qMax(3, int(QString::number(qMax(total, n)).size())), u'0');
        else if (key == QLatin1String("count")) v = QString::number(total);
        else if (key == QLatin1String("name")) v = item.stem;
        else if (key == QLatin1String("date") || key == QLatin1String("today")) v = dated(QDate::currentDate(), format, QStringLiteral("yyyy-MM-dd"));
        else if (key == QLatin1String("now")) v = dated(QDateTime::currentDateTime(), format, QStringLiteral("yyyy-MM-dd HH.mm"));
        else if (key == QLatin1String("time")) v = dated(QDateTime::currentDateTime(), format, QStringLiteral("HH:mm"));
        else if (item.details.contains(key)) {
            const QVariant d = item.details.value(key);
            v = format.isEmpty() && d.typeId() != QMetaType::QDateTime ? d.toString() : dated(d, format, QStringLiteral("yyyy-MM-dd"));
        } else if (key == QLatin1String("file") && item.isFile()) v = fi.fileName();
        else if (key == QLatin1String("ext") && item.isFile()) v = fi.suffix().toLower();
        else if (key == QLatin1String("folder") && item.isFile()) v = placeWords(fi.absolutePath());
        else if (key == QLatin1String("size") && item.isFile()) v = sizeWords(fi.size());
        else if (key == QLatin1String("modified") && item.isFile()) v = dated(fi.lastModified(), format, QStringLiteral("yyyy-MM-dd"));
        else if (key == QLatin1String("text") && (item.hasText || kindOfItem(item) == QLatin1String("text"))) v = textOf(item, 64 * 1024);
        else if (lookup()) {
            const QVariant d = lookup()(item, key);
            if (d.isValid()) v = dated(d, format, QStringLiteral("yyyy-MM-dd"));
            else known = false;
        } else known = false;
        out += text.mid(last, m.capturedStart() - last);
        if (!known) out += m.captured(0);
        else {
            if (forPath) {
                v = v.simplified().left(100);
                for (QChar &c : v)
                    if (c == u'/' || c == u'\\' || c.unicode() < 32) c = u'-';
                if (v == QLatin1String(".") || v == QLatin1String("..")) v = QStringLiteral("-");
            }
            out += v;
        }
        last = m.capturedEnd();
    }
    out += text.mid(last);
    return out;
}

QStringList detailKeys(const Item &item)
{
    QStringList k{QStringLiteral("name"), QStringLiteral("n"), QStringLiteral("date")};
    const QString kind = kindOfItem(item);
    if (item.isFile()) k << QStringLiteral("file") << QStringLiteral("ext") << QStringLiteral("folder") << QStringLiteral("size") << QStringLiteral("modified");
    if (kind == QLatin1String("pictures")) k << QStringLiteral("taken") << QStringLiteral("width") << QStringLiteral("height");
    if (kind == QLatin1String("text")) k << QStringLiteral("text");
    for (auto it = item.details.cbegin(); it != item.details.cend(); ++it)
        if (!k.contains(it.key())) k << it.key();
    return k;
}

QJsonObject NodeResult::toJson() const
{
    QJsonObject o{{"id", id}, {"in", in}, {"out", out}, {"no", no}, {"ms", ms}};
    if (failed) o.insert("failed", failed);
    if (tries) o.insert("tries", tries);
    if (!items.isEmpty()) o.insert("items", QJsonArray::fromVariantList(items));
    if (!error.isEmpty()) o.insert("error", error);
    if (!code.isEmpty()) o.insert("code", code);
    if (!notes.isEmpty()) o.insert("notes", QJsonArray::fromStringList(notes));
    if (!samples.isEmpty()) o.insert("samples", QJsonArray::fromVariantList(samples));
    return o;
}

NodeResult NodeResult::fromJson(const QJsonObject &o)
{
    NodeResult r;
    r.id = o.value("id").toString();
    r.in = o.value("in").toInt();
    r.out = o.value("out").toInt();
    r.no = o.value("no").toInt();
    r.failed = o.value("failed").toInt();
    r.tries = o.value("tries").toInt();
    r.items = o.value("items").toArray().toVariantList();
    r.ms = qint64(o.value("ms").toDouble());
    r.error = o.value("error").toString();
    r.code = o.value("code").toString();
    for (const QJsonValue &v : o.value("notes").toArray()) r.notes.append(v.toString());
    r.samples = o.value("samples").toArray().toVariantList();
    return r;
}

// A run that took what you copied keeps no text: not what reached the end,
// not what boxes said, not the texts' first words as the items' names
// (passwords are often copied from apps that don't mark them secret)
static QJsonObject withoutTexts(QJsonObject node)
{
    const auto plain = [](const QJsonValue &v) {
        const QString s = v.toString();
        return s.startsWith(u'“') || s == QLatin1String("(no text)") ? QJsonValue(QStringLiteral("(text)")) : v;
    };
    QJsonArray items;
    for (const QJsonValue &v : node.value("items").toArray()) {
        QJsonObject m = v.toObject();
        m.remove("log");
        m.insert("in", plain(m.value("in")));
        QJsonArray outs;
        for (const QJsonValue &o : m.value("out").toArray()) outs.append(plain(o));
        m.insert("out", outs);
        items.append(m);
    }
    if (!items.isEmpty()) node.insert("items", items);
    node.remove("notes");
    node.remove("samples");
    return node;
}

QJsonObject RunResult::toJson() const
{
    QJsonArray nd;
    for (const NodeResult &n : nodes) nd.append(copied ? withoutTexts(n.toJson()) : n.toJson());
    QJsonObject o{{"run", runId}, {"flow", flowId}, {"at", at}, {"ended", ended}, {"by", by}, {"files", files}, {"skipped", skipped},
                  {"ok", ok}, {"tried", tried}, {"nodes", nd}, {"outputs", QJsonArray::fromStringList(outputs)}};
    if (!stoppedAt.isEmpty()) o.insert("stoppedAt", stoppedAt);
    if (!why.isEmpty()) o.insert("why", why);
    if (!keep.isEmpty()) o.insert("keep", keep);
    if (!texts.isEmpty() && !copied) o.insert("texts", QJsonArray::fromStringList(texts));
    if (!name.isEmpty()) o.insert("name", name);
    if (copied) o.insert("copied", true);
    return o;
}

RunResult RunResult::fromJson(const QJsonObject &o)
{
    RunResult r;
    r.runId = o.value("run").toString();
    r.flowId = o.value("flow").toString();
    r.at = qint64(o.value("at").toDouble());
    r.ended = qint64(o.value("ended").toDouble());
    r.by = o.value("by").toString();
    r.files = o.value("files").toInt();
    r.skipped = o.value("skipped").toInt();
    r.ok = o.value("ok").toBool();
    r.tried = o.value("tried").toBool();
    r.stoppedAt = o.value("stoppedAt").toString();
    r.why = o.value("why").toString();
    r.keep = o.value("keep").toString();
    for (const QJsonValue &v : o.value("nodes").toArray()) r.nodes.append(NodeResult::fromJson(v.toObject()));
    for (const QJsonValue &v : o.value("outputs").toArray()) r.outputs.append(v.toString());
    for (const QJsonValue &v : o.value("texts").toArray()) r.texts.append(v.toString());
    r.name = o.value("name").toString();
    r.copied = o.value("copied").toBool();
    return r;
}

namespace
{
QString runsFile(const QString &flowId) { return stateDir() + QStringLiteral("/runs/") + flowId + QStringLiteral(".jsonl"); }
}

bool appendRunRecord(const RunResult &run)
{
    if (!validId(run.flowId) || run.tried) return false;
    QDir().mkpath(stateDir() + QStringLiteral("/runs"));
    QFile f(runsFile(run.flowId));
    // Keep the file small: past 400 runs, the oldest half goes
    if (f.size() > 400 * 4096) {
        QList<RunResult> keep = runsOf(run.flowId, 200);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            for (int i = keep.size() - 1; i >= 0; --i) f.write(QJsonDocument(keep.at(i).toJson()).toJson(QJsonDocument::Compact) + '\n');
            f.close();
        }
    }
    if (!f.open(QIODevice::Append)) return false;
    return f.write(QJsonDocument(run.toJson()).toJson(QJsonDocument::Compact) + '\n') > 0;
}

QList<RunResult> runsOf(const QString &flowId, int last)
{
    QList<RunResult> out;
    QFile f(runsFile(flowId));
    if (!validId(flowId) || !f.open(QIODevice::ReadOnly)) return out;
    const QList<QByteArray> lines = f.readAll().split('\n');
    for (int i = lines.size() - 1; i >= 0 && out.size() < last; --i) {
        if (lines.at(i).trimmed().isEmpty()) continue;
        const QJsonDocument d = QJsonDocument::fromJson(lines.at(i));
        if (d.isObject()) out.append(RunResult::fromJson(d.object()));
    }
    return out;
}

void cleanWorkRoot()
{
    const QDateTime old = QDateTime::currentDateTime().addDays(-7), tries = QDateTime::currentDateTime().addDays(-1);
    const QFileInfoList dirs = QDir(workRoot()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &d : dirs) {
        const bool isTry = d.fileName().startsWith(QLatin1String("try-"));
        if (d.lastModified() < (isTry ? tries : old)) QDir(d.absoluteFilePath()).removeRecursively();
    }
}

QString folderPath(const QString &setting)
{
    QString p = setting.trimmed();
    if (p == QLatin1String("~")) return QDir::homePath();
    if (p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
    if (!p.startsWith(u'/')) p = QDir::homePath() + u'/' + p;
    return QDir::cleanPath(p);
}

QString patternName(const QString &pattern, const QString &stem, int n, int total)
{
    Item i;
    i.stem = stem;
    return patternNameFor(pattern, i, n, total);
}

QString patternNameFor(const QString &pattern, const Item &item, int n, int total)
{
    QString p = fillDetails(pattern.trimmed().isEmpty() ? QStringLiteral("{name}") : pattern, item, n, total, true);
    // Not a path: slashes and the like become dashes
    for (QChar &c : p)
        if (c == u'/' || c == u'\\' || c.unicode() < 32) c = u'-';
    p = p.trimmed();
    if (p.isEmpty() || p == QLatin1String(".") || p == QLatin1String("..")) p = item.stem.isEmpty() ? QStringLiteral("file") : item.stem;
    return p.left(200);
}

QString folderPathFor(const QString &setting, const Item &item, int n, int total)
{
    return folderPath(fillDetails(setting, item, n, total, true));
}

QStringList filesToUse(const Flow &flow)
{
    QStringList out;
    const Node *st = flow.start();
    if (!st) return out;
    const QVariantMap s = withDefaults(*st);
    const QString from = s.value("from").toString();
    if (from.trimmed().isEmpty()) return out;
    const QString dir = folderPath(from);
    qint64 since = 0;
    if (s.value("which").toString() != QLatin1String("all")) {
        // New since the last run that went through (or since the workflow was made)
        for (const RunResult &r : runsOf(flow.id, 50))
            if (r.ok) { since = r.at; break; }
        if (!since) since = flow.made;
    }
    QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot);
    while (it.hasNext()) {
        const QString path = it.next();
        const QFileInfo fi(path);
        if (fi.fileName().startsWith(u'.')) continue;
        if (since && fi.lastModified().toMSecsSinceEpoch() <= since && fi.birthTime().toMSecsSinceEpoch() <= since) continue;
        out.append(path);
        if (out.size() >= 5000) break;
    }
    out.sort();
    return out;
}
}
