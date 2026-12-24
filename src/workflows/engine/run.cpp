// Running a workflow along its wires (run.h).
//
// 0.9.7: items go through one at a time. A box that gathers (or does one
// thing once) takes everything that reached it, and waits while something
// before it has items waiting. What a box can't do for one item goes out of
// its "didn't work" plug (kErrPort) with {why} and {code}, or waits in the
// kept folder; what's the box's own problem (a drive not there, no room,
// stopped) stops the box at once, and what it hadn't done waits too. Other
// branches carry on. "Run again from here" runs every box that has items
// waiting, the finished ones never again.
#include "run.h"

#include "actions.h"
#include "catalog.h"
#include "client.h"
#include "meta.h"
#include "trust.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <memory>

namespace wf
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("workflows", text); }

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

bool reaches(const Flow &flow, const QString &from, const QString &to)
{
    QSet<QString> seen;
    QStringList todo{from};
    while (!todo.isEmpty()) {
        const QString n = todo.takeFirst();
        if (n == to) return true;
        if (seen.contains(n)) continue;
        seen.insert(n);
        for (const Wire &w : flow.wiresOutOf(n)) todo.append(w.to);
    }
    return false;
}

QJsonObject pendingJson(const QMap<QString, QList<Item>> &pending, const QStringList &done)
{
    QJsonObject p;
    for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
        if (it.value().isEmpty()) continue;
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
    const QString kept = QFileInfo(dir).canonicalFilePath() + u'/';
    for (auto it = p.begin(); it != p.end(); ++it) {
        QList<Item> items;
        for (const QJsonValue &v : it.value().toArray()) {
            const Item i = Item::fromJson(v.toObject());
            // A kept file must still be inside the kept folder, or one of yours
            if (i.isFile() && !i.original && !QFileInfo(i.path).canonicalFilePath().startsWith(kept)) continue;
            items.append(i);
        }
        pending->insert(it.key(), items);
    }
    for (const QJsonValue &v : o.value("done").toArray()) done->append(v.toString());
    return true;
}

// A finished run's results that no box saved anywhere go to Downloads, so
// they aren't lost when the run's folder goes
QString keepResult(const QString &path)
{
    const QString dir = QDir::homePath() + QStringLiteral("/Downloads");
    QDir().mkpath(dir);
    const QFileInfo fi(path);
    QString to = dir + u'/' + fi.fileName();
    for (int i = 2; QFileInfo::exists(to); ++i) to = dir + u'/' + fi.completeBaseName() + u' ' + QString::number(i) + (fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix());
    if (QFile::rename(path, to) || (QFile::copy(path, to) && QFile::remove(path))) return to;
    return path;
}

// Details only the engine finds: a photo's date taken and camera, a picture's size
QVariant engineDetail(const Item &item, const QString &key)
{
    if (!item.isFile()) return {};
    if (key == QLatin1String("taken") || key == QLatin1String("camera")) {
        static QHash<QString, Pictures::Details> cache;
        if (!cache.contains(item.path)) {
            if (cache.size() > 2000) cache.clear();
            cache.insert(item.path, kindOfFile(item.path) == QLatin1String("pictures") ? Pictures::readDetails(item.path) : Pictures::Details());
        }
        const Pictures::Details &d = cache[item.path];
        if (key == QLatin1String("camera")) return d.camera;
        // No date in the camera's details: when the file was last changed
        return d.taken.isValid() ? QVariant(d.taken) : QVariant(QFileInfo(item.path).lastModified());
    }
    if (key == QLatin1String("width") || key == QLatin1String("height")) {
        QImageReader r(item.path);
        r.setAutoTransform(true);
        const QSize s = r.size();
        if (!s.isValid()) return {};
        return key == QLatin1String("width") ? s.width() : s.height();
    }
    return {};
}

QVariantMap lookInside(const Item &in, const ActionOutcome &out, qint64 ms, const QString &log)
{
    QVariantList outs;
    for (const Item &i : out.yes.mid(0, 3)) outs.append(itemLabel(i));
    for (const Item &i : out.no.mid(0, 3)) outs.append(itemLabel(i));
    QVariantMap details;
    static const QStringList shown{"exit", "choice", "status", "took", "replaced", "lines", "part", "saved", "tool"};
    const Item &after = !out.yes.isEmpty() ? out.yes.first() : !out.no.isEmpty() ? out.no.first() : in;
    for (const QString &k : shown) {
        if (after.details.contains(k)) details.insert(k, after.details.value(k));
        else if (out.details.contains(k)) details.insert(k, out.details.value(k));
    }
    if (!out.no.isEmpty() && out.yes.isEmpty()) details.insert(QStringLiteral("went"), QStringLiteral("no"));
    QVariantMap m{{"in", itemLabel(in)}, {"out", outs}, {"ok", out.error.isEmpty()}, {"ms", ms}, {"log", log.right(2000)}, {"details", details}};
    if (!out.error.isEmpty()) { m.insert("why", out.error); m.insert("code", out.code); }
    return m;
}
} // namespace

RunResult runFlow(const Flow &flow, const QStringList &inputs, const RunOptions &opt)
{
    // Files (and folders, when the start takes anything) of yours
    const Node *st = flow.start();
    const QString accepts = st ? withDefaults(*st).value("accepts").toString() : QString();
    QList<Item> in;
    int skipped = 0;
    if (opt.again.isEmpty()) {
        for (const QString &p : inputs) {
            const QFileInfo fi(p);
            if (!fi.exists() || (fi.isDir() && accepts != QLatin1String("files"))) { ++skipped; continue; }
            Item i{fi.absoluteFilePath(), fi.isDir() ? fi.fileName() : fi.completeBaseName(), true, {}, false, {}};
            const QString k = kindOfItem(i);
            if (accepts == QLatin1String("nothing") || (accepts == QLatin1String("files") ? k == QLatin1String("go") : !kindFits(k, accepts))) { ++skipped; continue; }
            in.append(i);
        }
        for (const Item &t : opt.texts) {
            if (accepts == QLatin1String("text") || accepts == QLatin1String("files")) in.append(t);
            else ++skipped;
        }
        if (in.isEmpty() && accepts == QLatin1String("nothing")) in.append(Item::go());
        else if (in.isEmpty() && accepts == QLatin1String("text") && inputs.isEmpty()) in.append(Item::ofText(QString()));
        for (Item &i : in)
            for (auto d = opt.details.cbegin(); d != opt.details.cend(); ++d) i.details.insert(d.key(), d.value());
    }
    return runFlowItems(flow, in, opt, skipped);
}

RunResult runFlowItems(const Flow &flow, const QList<Item> &startItems, const RunOptions &opt, int skipped)
{
    static const bool looked = (setDetailLookup(engineDetail), true);
    Q_UNUSED(looked);
    RunResult res;
    res.flowId = flow.id;
    res.name = flow.name;
    res.at = QDateTime::currentMSecsSinceEpoch();
    res.by = opt.again.isEmpty() ? opt.by : QStringLiteral("again");
    res.tried = opt.tryOnly;
    res.runId = newRunId();
    res.skipped = skipped;
    for (const Node &n : flow.nodes)
        if (n.action == QLatin1String("clip.get")) res.copied = true;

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
    if (!opt.tryOnly && !isAllowed(flow))
        return refuse(tr("It isn’t allowed to run yet: open it in Zirah Workflows, look it over and allow it."), QStringLiteral("refused"));
    const QStringList steps = order(flow);
    if (steps.isEmpty()) return refuse(tr("It has no start."), QStringLiteral("refused"));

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
            return refuse(tr("That run’s files aren’t kept any more (they go after 7 days). Run it from the start."), QStringLiteral("notfound"));
        dir = keep;
        for (const auto &l : pending) res.files += int(l.size());
    } else {
        if (dir.isEmpty()) dir = workRoot() + u'/' + (opt.tryOnly ? QStringLiteral("try-") : QString()) + res.runId;
        QDir().mkpath(dir);
        res.files = int(startItems.size());
        pending.insert(flow.start()->id, startItems);
    }

    std::unique_ptr<pdfrender::Client> pdf;
    auto pdfClient = [&]() -> pdfrender::Client * {
        if (!pdf) pdf = std::make_unique<pdfrender::Client>();
        return pdf.get();
    };
    const auto sleepFor = [&](int ms) {
        if (opt.sleep) { opt.sleep(ms); return; }
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms && !(opt.cancelled && opt.cancelled())) QThread::msleep(ulong(qMin<qint64>(200, ms - t.elapsed())));
    };

    QSet<QString> waitingAt;     // boxes with items waiting for "Run again"
    bool halted = false;         // stopped: nothing more runs
    QString firstWhy;
    int stepNo = 0;
    for (const QString &id : steps) {
        ++stepNo;
        const Node *node = flow.node(id);
        const bool gathers = gathersAll(*node);
        const bool isStart = node->action == QLatin1String("start");
        if (isStart && !opt.again.isEmpty()) {   // carrying on: the start took its items last time
            NodeResult nr;
            nr.id = id;
            res.nodes.append(nr);
            continue;
        }
        QList<Item> items = pending.take(id);
        NodeResult nr;
        nr.id = id;
        nr.in = int(items.size());
        if (items.isEmpty() && !isStart) { res.nodes.append(nr); continue; }
        if (halted) { pending.insert(id, items); res.nodes.append(nr); continue; }
        // A box that takes everything at once waits while anything before it waits
        if (gathers) {
            bool before = false;
            for (const QString &w : std::as_const(waitingAt)) before |= reaches(flow, w, id);
            if (before) {
                pending.insert(id, items);
                waitingAt.insert(id);
                nr.code = QStringLiteral("waiting");
                res.nodes.append(nr);
                continue;
            }
        }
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
        ctx.flowId = flow.id;
        ctx.runId = res.runId;
        ctx.by = res.by;
        ctx.total = int(items.size());
        ctx.session = opt.session;
        ctx.sleep = opt.sleep;
        // "When it doesn't work": tries again, waiting between
        const int tries = qBound(0, node->set.value(QStringLiteral("tries"), 0).toInt(), 10);
        const int tryWaitMs = int(qBound(0.0, node->set.value(QStringLiteral("tryWait"), 10).toDouble(), 3600.0) * 1000);
        const bool hasErrWire = !flow.wiresOutOf(id, kErrPort).isEmpty();
        auto attempt = [&](const QList<Item> &batch, int first) {
            for (int t = 0;; ++t) {
                ctx.first = first;
                ActionOutcome out = runAction(ctx, batch);
                static const QStringList noRetry{"refused", "stopped", "denied", "nobody", "missing"};
                if (out.error.isEmpty() || noRetry.contains(out.code) || t >= tries || opt.tryOnly) return out;
                ++nr.tries;
                sleepFor(tryWaitMs);
                if (opt.cancelled && opt.cancelled()) return out;
            }
        };
        QElapsedTimer took;
        took.start();
        QList<Item> yes, no, err, failedHere;
        QString boxError, boxCode;
        const auto didntWork = [&](const Item &it, const ActionOutcome &out) {
            ++nr.failed;
            if (firstWhy.isEmpty()) firstWhy = out.error;
            if (hasErrWire) {
                Item f = it;
                for (auto d = out.details.cbegin(); d != out.details.cend(); ++d) f.details.insert(d.key(), d.value());
                f.details.insert(QStringLiteral("why"), out.error);
                f.details.insert(QStringLiteral("code"), out.code);
                err.append(f);
            } else {
                failedHere.append(it);
                if (boxError.isEmpty()) { boxError = out.error; boxCode = out.code; }
            }
        };
        if (isStart) {
            yes = items;
        } else if (gathers) {
            QElapsedTimer t;
            t.start();
            const ActionOutcome out = attempt(items, 0);
            if (nr.items.size() < 40) {
                QVariantMap m = lookInside(items.isEmpty() ? Item::go() : items.first(), out, t.elapsed(), ctx.log);
                if (items.size() > 1) m.insert("in", kindWord(kindOfItem(items.first()), int(items.size())));
                nr.items.append(m);
            }
            if (out.error.isEmpty()) { yes = out.yes; no = out.no; }
            else if (boxWide(out.code) || !hasErrWire) {
                pending.insert(id, items);
                waitingAt.insert(id);
                boxError = out.error;
                boxCode = out.code;
                nr.failed = int(items.size());
                if (firstWhy.isEmpty()) firstWhy = out.error;
                if (out.code == QLatin1String("stopped")) halted = true;
            } else {
                for (const Item &it : items) didntWork(it, out);
            }
        } else {
            for (int i = 0; i < items.size(); ++i) {
                if (opt.cancelled && opt.cancelled()) {
                    pending.insert(id, failedHere + items.mid(i));
                    failedHere.clear();
                    waitingAt.insert(id);
                    boxError = tr("Stopped");
                    boxCode = QStringLiteral("stopped");
                    halted = true;
                    break;
                }
                if (opt.itemProgress) opt.itemProgress(id, i, int(items.size()));
                QElapsedTimer t;
                t.start();
                const ActionOutcome out = attempt({items.at(i)}, i);
                if (nr.items.size() < 40) nr.items.append(lookInside(items.at(i), out, t.elapsed(), ctx.log));
                if (out.error.isEmpty()) { yes += out.yes; no += out.no; continue; }
                if (boxWide(out.code)) {
                    // The box's own problem: this one and the rest wait
                    pending.insert(id, failedHere + items.mid(i));
                    failedHere.clear();
                    waitingAt.insert(id);
                    boxError = out.error;
                    boxCode = out.code;
                    nr.failed += int(items.size()) - i;
                    if (firstWhy.isEmpty()) firstWhy = out.error;
                    if (out.code == QLatin1String("stopped")) halted = true;
                    break;
                }
                didntWork(items.at(i), out);
            }
            if (!failedHere.isEmpty()) {
                pending.insert(id, failedHere);
                waitingAt.insert(id);
                if (failedHere.size() > 1 || items.size() > 1)
                    boxError = tr("%1 of %2 didn’t work: %3").arg(failedHere.size()).arg(items.size()).arg(boxError);
            }
        }
        nr.ms = took.elapsed();
        nr.out = int(yes.size());
        nr.no = int(no.size());
        if (!boxError.isEmpty()) {
            nr.error = boxError;
            nr.code = boxCode;
            if (res.stoppedAt.isEmpty()) { res.stoppedAt = id; res.why = boxError; }
        }
        res.nodes.append(nr);
        if (!waitingAt.contains(id)) done.append(id);
        // Along the wires: yes out of 0, no out of 1, didn't work out of kErrPort.
        // An item going two ways gets a copy for each further way, so one box
        // moving it can't take it from the other.
        for (int port : {0, 1, kErrPort}) {
            const QList<Item> &these = port == 0 ? yes : port == 1 ? no : err;
            if (these.isEmpty()) continue;
            const QList<Wire> ws = flow.wiresOutOf(id, port);
            if (ws.isEmpty()) {
                for (const Item &i : these) {
                    if (opt.ended) opt.ended(i);
                    if (i.isFile()) res.outputs.append(i.path);
                    else if (i.hasText) {
                        if (res.texts.size() < 20) res.texts.append(i.text.left(64 * 1024));
                        // A long text that went nowhere is kept as a file too
                        if (i.text.size() > 64 * 1024 && !opt.tryOnly && !res.copied) {
                            QDir().mkpath(dir + QStringLiteral("/ends"));
                            const QString p = dir + QStringLiteral("/ends/") + patternNameFor(QStringLiteral("{name}"), i, 1, 1) + QStringLiteral(".txt");
                            QSaveFile f(p);
                            if (f.open(QIODevice::WriteOnly) && f.write(i.text.toUtf8()) >= 0 && f.commit()) res.outputs.append(p);
                        }
                    }
                }
                continue;
            }
            for (int k = 0; k < ws.size(); ++k) {
                QList<Item> give = these;
                if (k > 0) {
                    const QString copies = dir + u'/' + id + QStringLiteral("-to-") + ws.at(k).to;
                    QDir().mkpath(copies);
                    for (Item &i : give) {
                        if (i.original || !i.isFile() || QFileInfo(i.path).isDir()) continue;
                        const QString c = copies + u'/' + QFileInfo(i.path).fileName();
                        QFile::copy(i.path, c);
                        i.path = c;
                    }
                }
                pending[ws.at(k).to] += give;
            }
        }
    }
    // All steps done; a stopped run says nothing more (the top bar would show
    // its last step as reached a moment before "Stopped")
    if (opt.progress && !halted) opt.progress(QString(), int(steps.size()), int(steps.size()));
    // Results that reached an end inside the run's folder go to Downloads
    if (!opt.tryOnly) {
        const QString canon = QFileInfo(dir).canonicalFilePath() + u'/';
        for (QString &p : res.outputs)
            if (QFileInfo(p).canonicalFilePath().startsWith(canon)) p = keepResult(p);
    }
    res.ok = waitingAt.isEmpty() && !halted;
    if (!res.ok) {
        if (res.why.isEmpty()) res.why = firstWhy;
        if (res.copied && !opt.tryOnly) {
            QDir(dir).removeRecursively();   // what was copied isn't kept waiting on disk: run it again from the start
        } else if (!opt.tryOnly) {
            QSaveFile f(dir + QStringLiteral("/pending.json"));
            if (f.open(QIODevice::WriteOnly)) {
                f.write(QJsonDocument(pendingJson(pending, done)).toJson(QJsonDocument::Compact));
                f.commit();
            }
            res.keep = dir;
        }
    } else if (!opt.tryOnly) {
        QDir(dir).removeRecursively();
    }
    res.ended = QDateTime::currentMSecsSinceEpoch();
    if (!opt.tryOnly) appendRunRecord(res);
    return res;
}
}
