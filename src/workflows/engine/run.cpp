// Running a workflow along its wires (run.h).
#include "run.h"

#include "actions.h"
#include "catalog.h"
#include "client.h"
#include "trust.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>
#include <memory>

namespace wf
{
namespace
{
QString newRunId()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-")) +
           QString::number(QRandomGenerator::global()->bounded(0x10000), 16).rightJustified(4, u'0');
}

// The boxes the start reaches, in an order where every box comes after the
// boxes that feed it
QStringList order(const Flow &flow)
{
    const Node *st = flow.start();
    if (!st) return {};
    QSet<QString> reach{st->id};
    QStringList todo{st->id};
    while (!todo.isEmpty()) {
        const QString n = todo.takeFirst();
        for (const Wire &w : flow.wiresOutOf(n))
            if (!reach.contains(w.to)) { reach.insert(w.to); todo.append(w.to); }
    }
    QHash<QString, int> waiting;
    for (const QString &n : reach) {
        int k = 0;
        for (const Wire &w : flow.wiresInto(n))
            if (reach.contains(w.from)) ++k;
        waiting.insert(n, k);
    }
    QStringList out, ready{st->id};
    while (!ready.isEmpty()) {
        const QString n = ready.takeFirst();
        out.append(n);
        for (const Wire &w : flow.wiresOutOf(n))
            if (reach.contains(w.to) && --waiting[w.to] == 0) ready.append(w.to);
    }
    return out;
}

QJsonObject pendingJson(const QMap<QString, QList<Item>> &pending, const QStringList &done)
{
    QJsonObject p;
    for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
        QJsonArray a;
        for (const Item &i : it.value()) a.append(i.toJson());
        p.insert(it.key(), a);
    }
    return {{"pending", p}, {"done", QJsonArray::fromStringList(done)}};
}

bool loadPending(const QString &dir, QMap<QString, QList<Item>> *pending, QStringList *done)
{
    QFile f(dir + QStringLiteral("/pending.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject p = o.value("pending").toObject();
    for (auto it = p.begin(); it != p.end(); ++it) {
        QList<Item> items;
        for (const QJsonValue &v : it.value().toArray()) {
            const Item i = Item::fromJson(v.toObject());
            // A kept file must still be inside the kept folder, or one of yours
            if (!i.original && !QFileInfo(i.path).canonicalFilePath().startsWith(QFileInfo(dir).canonicalFilePath() + u'/')) continue;
            items.append(i);
        }
        pending->insert(it.key(), items);
    }
    for (const QJsonValue &v : o.value("done").toArray()) done->append(v.toString());
    return true;
}

// A finished run's results that no box saved anywhere go to Downloads, so
// they aren't lost when the run's folder goes
QString keepResult(const Item &it)
{
    const QString dir = QDir::homePath() + QStringLiteral("/Downloads");
    QDir().mkpath(dir);
    const QFileInfo fi(it.path);
    QString to = dir + u'/' + fi.fileName();
    for (int i = 2; QFileInfo::exists(to); ++i) to = dir + u'/' + fi.completeBaseName() + u' ' + QString::number(i) + (fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix());
    if (QFile::rename(it.path, to) || (QFile::copy(it.path, to) && QFile::remove(it.path))) return to;
    return it.path;
}
} // namespace

RunResult runFlow(const Flow &flow, const QStringList &inputs, const RunOptions &opt)
{
    RunResult res;
    res.flowId = flow.id;
    res.at = QDateTime::currentMSecsSinceEpoch();
    res.by = opt.again.isEmpty() ? opt.by : QStringLiteral("again");
    res.tried = opt.tryOnly;
    res.runId = newRunId();

    auto refuse = [&](const QString &why, const QString &code) {
        res.ok = false;
        res.why = why;
        NodeResult nr;
        nr.id = flow.start() ? flow.start()->id : QString();
        nr.error = why;
        nr.code = code;
        res.nodes.append(nr);
        res.stoppedAt = nr.id;
        res.ended = QDateTime::currentMSecsSinceEpoch();
        return res;
    };
    if (!opt.tryOnly && !isAllowed(flow.id))
        return refuse(QStringLiteral("It isn’t allowed to run yet: open it in Zirah Workflows, look it over and allow it."), QStringLiteral("refused"));
    const QStringList steps = order(flow);
    if (steps.isEmpty()) return refuse(QStringLiteral("It has no start."), QStringLiteral("refused"));

    QMap<QString, QList<Item>> pending;
    QStringList done;
    QString dir = opt.workDir;
    if (!opt.again.isEmpty()) {
        // Carry on: the kept folder of the run that stopped, and what waited in it
        QString keep;
        for (const RunResult &r : runsOf(flow.id, 200))
            if (r.runId == opt.again) { keep = r.keep; break; }
        if (keep.isEmpty() || !QFileInfo(keep).isDir() || !QFileInfo(keep).canonicalFilePath().startsWith(QFileInfo(workRoot()).canonicalFilePath() + u'/') ||
            !loadPending(keep, &pending, &done))
            return refuse(QStringLiteral("That run’s files aren’t kept any more (they go after 7 days). Run it from the start."), QStringLiteral("notfound"));
        dir = keep;
        for (const auto &l : pending) res.files += int(l.size());
    } else {
        if (dir.isEmpty()) dir = workRoot() + u'/' + (opt.tryOnly ? QStringLiteral("try-") : QString()) + res.runId;
        QDir().mkpath(dir);
        const Node *st = flow.start();
        const QString accepts = withDefaults(*st).value("accepts").toString();
        QList<Item> in;
        for (const QString &p : inputs) {
            const QFileInfo fi(p);
            if (!fi.isFile()) { ++res.skipped; continue; }
            if (!kindFits(kindOfFile(p), accepts)) { ++res.skipped; continue; }
            in.append({fi.absoluteFilePath(), fi.completeBaseName(), true});
        }
        res.files = int(in.size());
        pending.insert(st->id, in);
    }

    std::unique_ptr<pdfrender::Client> pdf;
    auto pdfClient = [&]() -> pdfrender::Client * {
        if (!pdf) pdf = std::make_unique<pdfrender::Client>();
        return pdf.get();
    };

    int stepNo = 0;
    for (const QString &id : steps) {
        ++stepNo;
        if (done.contains(id)) continue;
        const Node *node = flow.node(id);
        const QList<Item> items = pending.take(id);
        NodeResult nr;
        nr.id = id;
        nr.in = int(items.size());
        if (items.isEmpty() && node->action != QLatin1String("start")) { res.nodes.append(nr); done.append(id); continue; }
        if (opt.progress) opt.progress(id, stepNo - 1, int(steps.size()));
        ActionContext ctx;
        ctx.node = node;
        ctx.set = withDefaults(*node);
        ctx.dir = dir + u'/' + id;
        ctx.tryOnly = opt.tryOnly;
        ctx.result = &nr;
        ctx.cancelled = opt.cancelled;
        ctx.pdf = pdfClient;
        ctx.flowName = flow.name;
        QElapsedTimer t;
        t.start();
        const ActionOutcome out = runAction(ctx, items);
        nr.ms = t.elapsed();
        nr.out = int(out.yes.size());
        nr.no = int(out.no.size());
        if (!out.error.isEmpty()) {
            nr.error = out.error;
            nr.code = out.code;
            res.nodes.append(nr);
            res.stoppedAt = id;
            res.why = out.error;
            // What waits is kept: this box's files and what waits further on
            pending.insert(id, items);
            if (!opt.tryOnly) {
                QFile f(dir + QStringLiteral("/pending.json"));
                if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(pendingJson(pending, done)).toJson(QJsonDocument::Compact));
                res.keep = dir;
            }
            res.ended = QDateTime::currentMSecsSinceEpoch();
            if (!opt.tryOnly) appendRunRecord(res);
            return res;
        }
        res.nodes.append(nr);
        done.append(id);
        // Along the wires: yes out of 0, no out of 1. A file going two ways
        // gets a copy for each further way, so one box moving it can't take
        // it from the other.
        for (int port = 0; port < 2; ++port) {
            const QList<Item> &these = port == 0 ? out.yes : out.no;
            const QList<Wire> ws = flow.wiresOutOf(id, port);
            if (ws.isEmpty()) {
                for (const Item &i : these) res.outputs.append(i.path);
                continue;
            }
            for (int k = 0; k < ws.size(); ++k) {
                QList<Item> give = these;
                if (k > 0) {
                    const QString copies = dir + u'/' + id + QStringLiteral("-to-") + ws.at(k).to;
                    QDir().mkpath(copies);
                    for (Item &i : give) {
                        if (i.original) continue;
                        const QString c = copies + u'/' + QFileInfo(i.path).fileName();
                        QFile::copy(i.path, c);
                        i.path = c;
                    }
                }
                pending[ws.at(k).to] += give;
            }
        }
    }
    if (opt.progress) opt.progress(QString(), int(steps.size()), int(steps.size()));
    res.ok = true;
    if (!opt.tryOnly) {
        // What no box saved anywhere goes to Downloads
        const QString canon = QFileInfo(dir).canonicalFilePath() + u'/';
        for (QString &p : res.outputs)
            if (QFileInfo(p).canonicalFilePath().startsWith(canon)) p = keepResult({p, QFileInfo(p).completeBaseName(), false});
        QDir(dir).removeRecursively();
    }
    res.ended = QDateTime::currentMSecsSinceEpoch();
    if (!opt.tryOnly) appendRunRecord(res);
    return res;
}
}
