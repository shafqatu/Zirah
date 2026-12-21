#include "trust.h"

#include "catalog.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

namespace wf
{
namespace
{
QString allowedFile() { return stateDir() + QStringLiteral("/allowed.json"); }

QJsonObject readAllowed()
{
    QFile f(allowedFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeAllowed(const QJsonObject &o, QString *error)
{
    QDir().mkpath(stateDir());
    QSaveFile f(allowedFile());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("Zirah couldn’t note that it’s allowed: ") + f.errorString();
        return false;
    }
    return true;
}

QByteArray currentHash(const QString &id)
{
    QFile f(flowFile(id));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return fileHash(f.readAll());
}

QString shortPath(const QString &p) { return wf::placeWords(p); }

QVariantMap reach(const QString &kind, const QString &text, const QString &tone) { return {{"kind", kind}, {"text", text}, {"tone", tone}}; }
} // namespace

QByteArray fileHash(const QByteArray &bytes) { return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex(); }

bool isAllowed(const QString &id)
{
    if (!validId(id)) return false;
    const QByteArray h = currentHash(id);
    return !h.isEmpty() && readAllowed().value(id).toString().toLatin1() == h;
}

bool allow(const QString &id, QString *error)
{
    const QByteArray h = currentHash(id);
    if (h.isEmpty()) { if (error) *error = QStringLiteral("There’s no such workflow."); return false; }
    QJsonObject o = readAllowed();
    o.insert(id, QString::fromLatin1(h));
    return writeAllowed(o, error);
}

void forget(const QString &id)
{
    QJsonObject o = readAllowed();
    if (o.contains(id)) { o.remove(id); writeAllowed(o, nullptr); }
}

bool saveAllowed(const Flow &flow, QString *error)
{
    if (!saveFlow(flow, error)) return false;
    return allow(flow.id, error);
}

bool hasCommands(const Flow &flow)
{
    for (const Node &n : flow.nodes)
        if (n.action == QLatin1String("advanced.command")) return true;
    return false;
}

QVariantList reachOf(const Flow &flow)
{
    QVariantList out;
    QStringList reads, writes, changes;
    for (const Starter &s : flow.starters) {
        if (s.kind == QLatin1String("drop")) reads.append(QStringLiteral("the files you drop on it"));
        else if (s.kind == QLatin1String("files")) reads.append(QStringLiteral("the files you pick in Files"));
        else if (s.kind == QLatin1String("folder")) reads.append(QStringLiteral("new files in ") + shortPath(s.set.value("folder").toString()));
        else if (s.kind == QLatin1String("usb")) reads.append(QStringLiteral("files on USB drives"));
    }
    const Node *st = flow.start();
    if (st) {
        const QString from = withDefaults(*st).value("from").toString();
        if (!from.isEmpty()) reads.append(QStringLiteral("files in ") + shortPath(from));
    }
    bool command = false;
    QStringList commandTexts;
    for (const Node &n : flow.nodes) {
        const QVariantMap s = withDefaults(n);
        if (n.action == QLatin1String("files.copy") || n.action == QLatin1String("files.save")) writes.append(shortPath(s.value("folder").toString()));
        else if (n.action == QLatin1String("files.move")) changes.append(QStringLiteral("moves files into ") + shortPath(s.value("folder").toString()));
        else if (n.action == QLatin1String("files.rename")) changes.append(QStringLiteral("renames the files where they are"));
        else if (n.action == QLatin1String("advanced.command")) { command = true; commandTexts.append(s.value("command").toString()); }
    }
    reads.removeDuplicates(); writes.removeDuplicates(); changes.removeDuplicates();
    if (!reads.isEmpty()) out.append(reach(QStringLiteral("reads"), QStringLiteral("Reads ") + reads.join(QStringLiteral(", ")), QStringLiteral("ok")));
    if (!writes.isEmpty()) out.append(reach(QStringLiteral("writes"), QStringLiteral("Writes into ") + writes.join(QStringLiteral(", ")), QStringLiteral("ok")));
    for (const QString &c : changes) out.append(reach(QStringLiteral("changes"), c.left(1).toUpper() + c.mid(1), QStringLiteral("warn")));
    if (command) {
        // Hosts named in the commands: shown, though a command can reach anything
        static const QRegularExpression host(QStringLiteral("(?:https?|ftp|sftp|ssh|rsync)://([A-Za-z0-9.-]+)|\\b([A-Za-z0-9-]+(?:\\.[A-Za-z0-9-]+)*\\.(?:com|net|org|io|dev|app|example))\\b"));
        QStringList hosts;
        for (const QString &c : commandTexts) {
            auto it = host.globalMatch(c);
            while (it.hasNext()) {
                const auto m = it.next();
                hosts.append(m.captured(1).isEmpty() ? m.captured(2) : m.captured(1));
            }
        }
        hosts.removeDuplicates();
        if (!hosts.isEmpty()) out.append(reach(QStringLiteral("sends"), QStringLiteral("Can send to ") + hosts.join(QStringLiteral(", ")), QStringLiteral("bad")));
        out.append(reach(QStringLiteral("runs"), QStringLiteral("Runs a command: it can do anything you can"), QStringLiteral("warn")));
    }
    return out;
}

Flow withoutCommands(const Flow &flow)
{
    Flow f = flow;
    for (;;) {
        QString cmd;
        for (const Node &n : f.nodes)
            if (n.action == QLatin1String("advanced.command")) { cmd = n.id; break; }
        if (cmd.isEmpty()) break;
        const QList<Wire> ins = f.wiresInto(cmd), outs = f.wiresOutOf(cmd);
        f.wires.erase(std::remove_if(f.wires.begin(), f.wires.end(), [&](const Wire &w) { return w.from == cmd || w.to == cmd; }), f.wires.end());
        f.nodes.erase(std::remove_if(f.nodes.begin(), f.nodes.end(), [&](const Node &n) { return n.id == cmd; }), f.nodes.end());
        // What went in goes straight to where it went out, where it still fits
        for (const Wire &i : ins)
            for (const Wire &o : outs) {
                const Wire joined{i.from, i.out, o.to};
                if (canConnect(f, joined).isEmpty()) f.wires.append(joined);
            }
    }
    return f;
}

QString importFlow(const QString &path, const QString &via, QString *error)
{
    Flow f;
    if (!loadFlowFile(path, &f, error)) return {};
    const QStringList taken = flowIds();
    f.id = makeId(f.id.isEmpty() ? f.name : f.id, taken);
    if (f.origin.from.isEmpty()) f.origin.from = QStringLiteral("someone else");
    f.origin.via = via;
    f.origin.at = QDateTime::currentMSecsSinceEpoch();
    // Its starters stay as they were sent, but nothing runs until it's allowed
    if (!saveFlow(f, error)) return {};
    forget(f.id);
    return f.id;
}
}
