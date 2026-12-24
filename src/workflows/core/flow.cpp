#include "flow.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QCryptographicHash>

namespace wf
{
namespace
{
QString home() { return QDir::homePath(); }

QJsonObject mapToJson(const QVariantMap &m) { return QJsonObject::fromVariantMap(m); }

QPointF pointOf(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    return QPointF(a.at(0).toDouble(), a.at(1).toDouble());
}
QJsonArray pointJson(const QPointF &p) { return QJsonArray{qRound(p.x()), qRound(p.y())}; }
} // namespace

// ---- the file --------------------------------------------------------------------------------

QJsonObject Flow::toJson() const
{
    QJsonArray st, nd, wr, nt;
    for (const Starter &s : starters) st.append(QJsonObject{{"kind", s.kind}, {"set", mapToJson(s.set)}});
    for (const Node &n : nodes) nd.append(QJsonObject{{"id", n.id}, {"action", n.action}, {"pos", pointJson(n.pos)}, {"set", mapToJson(n.set)}});
    for (const Wire &w : wires) wr.append(QJsonObject{{"from", w.from}, {"out", w.out}, {"to", w.to}});
    for (const Note &n : notes) nt.append(QJsonObject{{"id", n.id}, {"pos", pointJson(n.pos)}, {"width", qRound(n.width)}, {"text", n.text}});
    QJsonObject o{{"zirahWorkflow", 1}, {"id", id}, {"name", name}, {"hue", hue}, {"made", made}, {"changed", changed},
                  {"starters", st}, {"nodes", nd}, {"wires", wr}, {"notes", nt}};
    if (!origin.isEmpty()) o.insert("origin", QJsonObject{{"from", origin.from}, {"via", origin.via}, {"at", origin.at}});
    if (!options.isEmpty()) o.insert("options", mapToJson(options));
    if (!questions.isEmpty()) {
        QJsonArray q;
        for (const Question &x : questions)
            q.append(QJsonObject{{"node", x.node}, {"key", x.key}, {"text", x.text}, {"type", x.type}, {"was", QJsonValue::fromVariant(x.was)}});
        o.insert("questions", q);
    }
    return o;
}

QString Flow::mode() const
{
    const QString m = options.value(QStringLiteral("mode")).toString();
    return m == QLatin1String("one") || m == QLatin1String("restart") ? m : QStringLiteral("queue");
}

Flow Flow::fromJson(const QJsonObject &o, QString *error)
{
    Flow f;
    auto fail = [&](const QString &why) { if (error) *error = why; return Flow(); };
    if (o.value("zirahWorkflow").toInt() != 1) return fail(QStringLiteral("This isn’t a Zirah workflow, or it’s from a newer Zirah."));
    f.id = o.value("id").toString();
    f.name = o.value("name").toString().left(120).trimmed();
    if (f.name.isEmpty()) f.name = QStringLiteral("Workflow");
    const QString hue = o.value("hue").toString();
    if (QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(hue).hasMatch()) f.hue = hue;
    f.made = qint64(o.value("made").toDouble());
    f.changed = qint64(o.value("changed").toDouble());
    for (const QJsonValue &v : o.value("starters").toArray()) {
        const QJsonObject s = v.toObject();
        f.starters.append({s.value("kind").toString(), s.value("set").toObject().toVariantMap()});
    }
    QStringList ids;
    for (const QJsonValue &v : o.value("nodes").toArray()) {
        const QJsonObject n = v.toObject();
        Node node{n.value("id").toString(), n.value("action").toString(), pointOf(n.value("pos")), n.value("set").toObject().toVariantMap()};
        if (node.id.isEmpty() || ids.contains(node.id) || node.action.isEmpty()) return fail(QStringLiteral("Two boxes have the same name, or one has none."));
        ids.append(node.id);
        f.nodes.append(node);
    }
    for (const QJsonValue &v : o.value("wires").toArray()) {
        const QJsonObject w = v.toObject();
        Wire wire{w.value("from").toString(), w.value("out").toInt(), w.value("to").toString()};
        if (!ids.contains(wire.from) || !ids.contains(wire.to) || ((wire.out < 0 || wire.out > 1) && wire.out != kErrPort)) continue;   // a loose wire: dropped
        if (!f.wires.contains(wire)) f.wires.append(wire);
    }
    for (const QJsonValue &v : o.value("notes").toArray()) {
        const QJsonObject n = v.toObject();
        f.notes.append({n.value("id").toString(), pointOf(n.value("pos")), qBound(120.0, n.value("width").toDouble(280), 600.0),
                        n.value("text").toString().left(1000)});
    }
    f.options = o.value("options").toObject().toVariantMap();
    for (const QJsonValue &v : o.value("questions").toArray()) {
        const QJsonObject q = v.toObject();
        if (f.questions.size() >= 20) break;
        f.questions.append({q.value("node").toString().left(64), q.value("key").toString().left(64), q.value("text").toString().left(200),
                            q.value("type").toString().left(16), q.value("was").toVariant()});
    }
    const QJsonObject og = o.value("origin").toObject();
    f.origin = {og.value("from").toString().left(80), og.value("via").toString().left(80), qint64(og.value("at").toDouble())};
    if (!f.start()) {
        // Every workflow has its start box; one without gets it back
        f.nodes.prepend({f.newNodeId(), QStringLiteral("start"), QPointF(40, 160), {}});
    }
    return f;
}

const Node *Flow::node(const QString &nid) const
{
    for (const Node &n : nodes)
        if (n.id == nid) return &n;
    return nullptr;
}
Node *Flow::node(const QString &nid)
{
    for (Node &n : nodes)
        if (n.id == nid) return &n;
    return nullptr;
}
const Node *Flow::start() const
{
    for (const Node &n : nodes)
        if (n.action == QLatin1String("start")) return &n;
    return nullptr;
}
QString Flow::newNodeId() const
{
    for (int i = 1;; ++i)
        if (!node(QStringLiteral("n%1").arg(i))) return QStringLiteral("n%1").arg(i);
}
QList<Wire> Flow::wiresInto(const QString &nid) const
{
    QList<Wire> out;
    for (const Wire &w : wires)
        if (w.to == nid) out.append(w);
    return out;
}
QList<Wire> Flow::wiresOutOf(const QString &nid, int port) const
{
    QList<Wire> out;
    for (const Wire &w : wires)
        if (w.from == nid && (port < 0 || w.out == port)) out.append(w);
    return out;
}
bool Flow::hasStarter(const QString &kind) const
{
    for (const Starter &s : starters)
        if (s.kind == kind) return true;
    return false;
}
Starter Flow::starter(const QString &kind) const
{
    for (const Starter &s : starters)
        if (s.kind == kind) return s;
    return {};
}

// ---- where things live -------------------------------------------------------------------------

QString flowsDir() { return home() + QStringLiteral("/.config/zirah/workflows"); }
QString flowFile(const QString &id) { return flowsDir() + u'/' + id + QStringLiteral(".fxflow"); }
QString stateDir() { return home() + QStringLiteral("/.local/state/zirah/workflows"); }
QString workRoot() { return home() + QStringLiteral("/.cache/zirah/workflows"); }

bool validId(const QString &id)
{
    // At most 39, so its job in Zirah Jobs ("workflow-" + id) fits Jobs' 48;
    // starts and ends with a letter or digit, as Jobs' ids do
    static const QRegularExpression re(QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,37}[a-z0-9])?$"));
    return re.match(id).hasMatch();
}

QString makeId(const QString &name, const QStringList &taken)
{
    QString base;
    for (const QChar c : name.toLower()) {
        if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9')) base += c;
        else if (!base.endsWith(u'-') && !base.isEmpty()) base += u'-';
    }
    base = base.left(34);   // room for "-99" and still within 39
    while (base.endsWith(u'-')) base.chop(1);
    if (base.isEmpty()) base = QStringLiteral("workflow");
    QString id = base;
    for (int i = 2; taken.contains(id); ++i) id = base + u'-' + QString::number(i);
    return id;
}

QStringList flowIds()
{
    QStringList out;
    const QStringList files = QDir(flowsDir()).entryList({QStringLiteral("*.fxflow")}, QDir::Files, QDir::Name);
    for (const QString &f : files) {
        const QString id = f.chopped(7);
        if (validId(id)) out.append(id);
    }
    return out;
}

bool loadFlowFile(const QString &path, Flow *flow, QString *error)
{
    QFile f(path);
    if (f.size() > 4 * 1024 * 1024) { if (error) *error = QStringLiteral("The file is too big to be a workflow."); return false; }
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("The file can’t be read."); return false; }
    QJsonParseError pe;
    const QByteArray bytes = f.read(4 * 1024 * 1024 + 1);
    if (bytes.size() > 4 * 1024 * 1024) { if (error) *error = QStringLiteral("The file is too big to be a workflow."); return false; }
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (!doc.isObject()) { if (error) *error = QStringLiteral("The file isn’t a workflow (it isn’t JSON)."); return false; }
    QString why;
    Flow fl = Flow::fromJson(doc.object(), &why);
    if (!why.isEmpty()) { if (error) *error = why; return false; }
    fl.loadedHash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    *flow = fl;
    return true;
}

bool loadFlow(const QString &id, Flow *flow, QString *error)
{
    if (!validId(id)) { if (error) *error = QStringLiteral("There’s no workflow called that."); return false; }
    if (!loadFlowFile(flowFile(id), flow, error)) return false;
    flow->id = id;   // the file's name wins over what it says inside
    return true;
}

QByteArray flowBytes(const Flow &flow) { return QJsonDocument(flow.toJson()).toJson(QJsonDocument::Indented); }

bool saveFlow(Flow flow, QString *error)
{
    if (!validId(flow.id)) { if (error) *error = QStringLiteral("The workflow has no proper name for its file."); return false; }
    QDir().mkpath(flowsDir());
    flow.changed = QDateTime::currentMSecsSinceEpoch();
    if (!flow.made) flow.made = flow.changed;
    QSaveFile f(flowFile(flow.id));
    if (!f.open(QIODevice::WriteOnly) || f.write(flowBytes(flow)) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("The workflow couldn’t be saved: ") + f.errorString();
        return false;
    }
    return true;
}

bool removeFlow(const QString &id) { return validId(id) && QFile::remove(flowFile(id)); }

Flow blankFlow(const QString &name, const QStringList &takenIds)
{
    Flow f;
    f.name = name.trimmed().isEmpty() ? QStringLiteral("New workflow") : name.trimmed();
    f.id = makeId(f.name, takenIds);
    f.made = QDateTime::currentMSecsSinceEpoch();
    f.nodes.append({QStringLiteral("n1"), QStringLiteral("start"), QPointF(40, 160), {{"accepts", "files"}}});
    f.starters.append({QStringLiteral("drop"), {{"desktop", true}}});
    return f;
}

// ---- kinds -------------------------------------------------------------------------------------

QString kindOfFile(const QString &path)
{
    static QMimeDatabase db;
    if (QFileInfo(path).isDir()) return QStringLiteral("folders");
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QStringList pics{"jpg", "jpeg", "png", "webp", "heic", "heif", "avif", "jxl", "tif", "tiff", "bmp", "gif", "dng", "cr2", "cr3", "nef", "arw", "orf", "rw2", "raf"};
    if (pics.contains(suffix)) return QStringLiteral("pictures");
    if (suffix == QLatin1String("pdf")) return QStringLiteral("pdf");
    if (suffix == QLatin1String("txt")) return QStringLiteral("text");
    const QString mime = db.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
    if (mime.startsWith(QLatin1String("image/"))) return QStringLiteral("pictures");
    if (mime == QLatin1String("application/pdf")) return QStringLiteral("pdf");
    return QStringLiteral("files");
}

bool kindFits(const QString &carried, const QString &input)
{
    if (input.isEmpty()) return true;
    // Any file: text too (written into a file when a box needs one), but not a
    // folder or a bare "go"
    if (input == QLatin1String("files")) return carried != QLatin1String("folders") && carried != QLatin1String("go");
    return carried == input;
}

QString kindWord(const QString &kind, int count)
{
    if (kind == QLatin1String("pictures")) return count == 1 ? QStringLiteral("1 picture") : QStringLiteral("%1 pictures").arg(count);
    if (kind == QLatin1String("pdf")) return count == 1 ? QStringLiteral("1 PDF") : QStringLiteral("%1 PDFs").arg(count);
    if (kind == QLatin1String("text")) return count == 1 ? QStringLiteral("1 text") : QStringLiteral("%1 texts").arg(count);
    if (kind == QLatin1String("folders")) return count == 1 ? QStringLiteral("1 folder") : QStringLiteral("%1 folders").arg(count);
    if (kind == QLatin1String("go")) return count == 1 ? QStringLiteral("once") : QStringLiteral("%1 times").arg(count);
    return count == 1 ? QStringLiteral("1 file") : QStringLiteral("%1 files").arg(count);
}

QString localFolder(const QString &path)
{
    static const std::pair<const char *, QStandardPaths::StandardLocation> known[] = {
        {"Desktop", QStandardPaths::DesktopLocation}, {"Documents", QStandardPaths::DocumentsLocation},
        {"Downloads", QStandardPaths::DownloadLocation}, {"Music", QStandardPaths::MusicLocation},
        {"Pictures", QStandardPaths::PicturesLocation}, {"Videos", QStandardPaths::MoviesLocation}};
    if (!path.startsWith(QLatin1String("~/"))) return path;
    const QString first = path.mid(2).section(u'/', 0, 0), rest = path.mid(2 + first.size());
    for (const auto &[name, l] : known) {
        if (first != QLatin1String(name)) continue;
        const QString real = QStandardPaths::writableLocation(l), h = QDir::homePath();
        return real.startsWith(h + u'/') ? u'~' + real.mid(h.size()) + rest : path;
    }
    return path;
}

void localFolders(Flow &flow)
{
    const auto fix = [](QVariantMap &set) {
        for (auto it = set.begin(); it != set.end(); ++it)
            if (it.value().typeId() == QMetaType::QString) it.value() = localFolder(it.value().toString());
    };
    for (Node &n : flow.nodes) fix(n.set);
    for (Starter &s : flow.starters) fix(s.set);
}

QString placeWords(const QString &path)
{
    QString p = path.trimmed();
    if (p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
    else if (p == QLatin1String("~")) p = QDir::homePath();
    p = QDir::cleanPath(p);
    QStringList parts;
    static const QRegularExpression media(QStringLiteral("^(?:/run)?/media/[^/]+/(.+)$"));
    const auto m = media.match(p);
    if (p == QDir::homePath()) return QStringLiteral("your Home");
    if (p.startsWith(QDir::homePath() + u'/')) parts = p.mid(QDir::homePath().size() + 1).split(u'/', Qt::SkipEmptyParts);
    else if (m.hasMatch()) parts = m.captured(1).split(u'/', Qt::SkipEmptyParts);
    else parts = p.split(u'/', Qt::SkipEmptyParts);
    return parts.isEmpty() ? QStringLiteral("/") : parts.join(QStringLiteral(" › "));
}
}
