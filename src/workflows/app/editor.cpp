#include "editor.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QStandardPaths>

#include "catalog.h"
#include "starters.h"
#include "trust.h"
#include "words.h"

#include <QDateTime>
#include <QFutureWatcher>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace
{
constexpr double kBoxW = 150, kStepX = 210, kStepY = 150;

QString runner()
{
    const QByteArray env = qgetenv("ZIRAH_WORKFLOW_RUN");
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-workflow-run") : QString::fromLocal8Bit(env);
}

// What a box makes in the run's folder (and so is lost to Downloads if nothing saves it)
bool makesFiles(const QString &action)
{
    return action.startsWith(QLatin1String("pictures.")) || action.startsWith(QLatin1String("pdf.")) || action == QLatin1String("files.zip");
}
} // namespace

Editor::Editor(QObject *parent) : QObject(parent) {}

// Starters touch Zirah Jobs (`systemctl --user`, up to a second): one at a
// time, in order, off the window's thread
void Editor::inBackground(QObject *context, std::function<QString()> work, std::function<void(const QString &)> done)
{
    static QThreadPool *pool = [] { auto *p = new QThreadPool; p->setMaxThreadCount(1); return p; }();
    auto *w = new QFutureWatcher<QString>(context);
    QObject::connect(w, &QFutureWatcher<QString>::finished, context, [w, done] { if (done) done(w->result()); w->deleteLater(); });
    w->setFuture(QtConcurrent::run(pool, std::move(work)));
}

void Editor::applyStartersLater(bool timesChanged)
{
    const wf::Flow flow = m_flow;
    inBackground(this, [flow, timesChanged] { return wf::applyStarters(flow, true, timesChanged); },
                 [this](const QString &problem) { if (!problem.isEmpty()) emit message(problem); });
}

bool Editor::open(const QString &id)
{
    wf::Flow f;
    QString err;
    if (!wf::loadFlow(id, &f, &err)) { emit message(err); return false; }
    close();
    m_flow = f;
    m_viewOnly = !wf::isAllowed(id);
    m_undo.clear();
    m_selected.clear();
    rebuild();
    refreshRuns();
    emit changed();
    emit selectionChanged();
    return true;
}

void Editor::close()
{
    clearTry();
    m_flow = wf::Flow();
    m_nodes.clear();
    m_wires.clear();
    m_runs.clear();
    m_undo.clear();
    m_selected.clear();
}

// ---- what QML sees ------------------------------------------------------------------------------

QVariantMap Editor::nodeMap(const wf::Node &n) const
{
    const wf::Action *a = wf::action(n.action);
    QString group = a ? a->group : QString(), fx;
    for (const wf::Group &g : wf::groups())
        if (g.id == group) fx = g.fx;
    QVariantList ins, outs;
    const bool isIf = n.action == QLatin1String("decide.if");
    const QString out = wf::kindOut(m_flow, n.id);
    if (n.action != QLatin1String("start")) ins.append(a ? a->in : QStringLiteral("files"));
    if (!a || !a->out.isEmpty()) {
        if (isIf) {
            outs.append(QVariantMap{{"kind", out}, {"label", QStringLiteral("yes")}, {"y", 42}});
            outs.append(QVariantMap{{"kind", out}, {"label", QStringLiteral("no")}, {"y", 76}});
        } else {
            outs.append(QVariantMap{{"kind", out}, {"label", QString()}, {"y", 54}});
        }
    }
    return {{"id", n.id}, {"action", n.action}, {"x", n.pos.x()}, {"y", n.pos.y()}, {"title", wf::boxTitle(m_flow, n)}, {"sub", wf::summary(n)},
            {"group", group}, {"fx", fx}, {"isStart", n.action == QLatin1String("start")}, {"isIf", isIf}, {"hazard", a && a->advanced},
            {"glyph", n.action == QLatin1String("start") ? (m_flow.starters.isEmpty() ? QStringLiteral("start") : m_flow.starters.first().kind) : isIf ? QStringLiteral("if") : QString()},
            {"ins", ins}, {"outs", outs}, {"kindIn", a ? a->in : QString()}, {"kindOut", out}, {"gather", wf::gathersAll(n)}, {"touchesOriginals", a && a->touchesOriginals},
            {"errPlug", n.action != QLatin1String("start")}, {"errKind", wf::kindOutOf(m_flow, n.id, wf::kErrPort)},
            {"errWired", [&] { for (const wf::Wire &w : m_flow.wires) if (w.from == n.id && w.out == wf::kErrPort) return true; return false; }()},
            {"tries", n.set.value(QStringLiteral("tries"), 0).toInt()}};
}

void Editor::rebuild()
{
    m_nodes.clear();
    m_wires.clear();
    for (const wf::Node &n : m_flow.nodes) m_nodes.append(nodeMap(n));
    for (const wf::Wire &w : m_flow.wires)
        m_wires.append(QVariantMap{{"from", w.from}, {"out", w.out}, {"to", w.to}, {"kind", wf::kindOutOf(m_flow, w.from, w.out)}, {"err", w.out == wf::kErrPort}});
    // Things worth knowing, in plain words
    m_problems.clear();
    const wf::Node *st = m_flow.start();
    if (st && m_flow.wiresOutOf(st->id).isEmpty()) m_problems.append(tr("Nothing is joined to the start yet: drag from its plug."));
    if (m_flow.starters.isEmpty()) m_problems.append(tr("Nothing starts it yet: pick a starter."));
    bool needsFrom = false;
    for (const wf::Starter &s : m_flow.starters) needsFrom |= !wf::starterBringsFiles(s.kind);
    if (st && needsFrom && wf::withDefaults(*st).value("from").toString().trimmed().isEmpty())
        m_problems.append(tr("Its starters bring no files: choose “Files to use” in the start box."));
    for (const wf::Node &n : m_flow.nodes) {
        if (makesFiles(n.action) && m_flow.wiresOutOf(n.id).isEmpty())
            m_problems.append(tr("What %1 makes goes to Downloads: add Save in a folder after it.").arg(wf::boxTitle(m_flow, n)));
        if (n.action == QLatin1String("advanced.command") && wf::withDefaults(n).value("command").toString().trimmed().isEmpty())
            m_problems.append(tr("Run a command has no command yet."));
    }
}

QVariantMap Editor::origin() const
{
    const wf::Origin &o = m_flow.origin;
    if (o.isEmpty()) return {};
    QString text = tr("From %1").arg(o.from.isEmpty() ? tr("someone else") : o.from);
    if (!o.via.isEmpty()) text += tr(", by %1").arg(o.via);
    if (o.at) text += QStringLiteral(", ") + words::when(o.at, true);
    return {{"from", o.from}, {"via", o.via}, {"at", o.at}, {"text", text}};
}

QVariantList Editor::notes() const
{
    QVariantList out;
    for (const wf::Note &n : m_flow.notes) out.append(QVariantMap{{"id", n.id}, {"x", n.pos.x()}, {"y", n.pos.y()}, {"w", n.width}, {"text", n.text}});
    return out;
}

QVariantList Editor::starters() const
{
    QVariantList out;
    for (wf::Starter s : m_flow.starters) {
        // Set times: as Zirah Jobs has them now (they may have been changed there)
        if (s.kind == QLatin1String("times")) {
            const QString jobs = wf::whenInJobs(m_flow.id);
            if (!jobs.isEmpty()) s.set.insert("when", jobs);
        }
        out.append(QVariantMap{{"kind", s.kind}, {"title", wf::starterTitle(s.kind)}, {"line", wf::starterLine(s)}, {"set", s.set}});
    }
    return out;
}

QString Editor::startLine() const
{
    if (m_flow.starters.isEmpty()) return tr("Nothing starts it yet");
    // Said with its time or folder: "Starts: every Friday at 17:00 (Zirah Jobs)",
    // "Starts: new files in a folder (in Downloads)"
    QStringList parts;
    for (const QVariant &v : starters()) {
        const QVariantMap s = v.toMap();
        const QString kind = s.value("kind").toString();
        QString part = s.value("title").toString();   // "Right-click in Files" → "right-click in Files"
        if (!part.isEmpty()) part[0] = part[0].toLower();
        if (kind == QLatin1String("times") && !s.value("set").toMap().value("when").toString().isEmpty())
            part = s.value("set").toMap().value("when").toString() + tr(" (Zirah Jobs)");
        else if (kind == QLatin1String("folder") || (kind == QLatin1String("usb") && !s.value("set").toMap().value("label").toString().isEmpty()))
            part += QStringLiteral(" (") + s.value("line").toString().replace(0, 1, s.value("line").toString().left(1).toLower()) + u')';
        parts.append(part);
    }
    return tr("Starts: %1").arg(parts.join(QStringLiteral(", ")));
}

QVariantList Editor::reach() const { return wf::reachOf(m_flow); }
bool Editor::hasCommands() const { return wf::hasCommands(m_flow); }

void Editor::setSelected(const QString &id)
{
    if (m_selected == id) return;
    m_selected = m_flow.node(id) ? id : QString();
    emit selectionChanged();
}

QVariantMap Editor::selection() const
{
    const wf::Node *n = m_flow.node(m_selected);
    if (!n) return {};
    const wf::Action *a = wf::action(n->action);
    if (!a) return {};
    const QVariantMap values = wf::withDefaults(*n);
    QVariantList fields;
    for (const wf::Field &f : a->fields) {
        bool visible = true;
        if (!f.showIf.isEmpty()) {
            const QString key = f.showIf.section(u'=', 0, 0);
            const QStringList allowed = f.showIf.section(u'=', 1).split(u'|');
            visible = allowed.contains(values.value(key).toString());
        }
        fields.append(QVariantMap{{"key", f.key}, {"type", f.type}, {"label", f.label}, {"options", f.options}, {"min", f.min}, {"max", f.max},
                                  {"unit", f.unit}, {"hint", f.hint}, {"value", values.value(f.key)}, {"visible", visible}});
    }
    QString groupName, fx;
    for (const wf::Group &g : wf::groups())
        if (g.id == a->group) { groupName = g.name; fx = g.fx; }
    if (n->action == QLatin1String("start")) groupName = tr("Where files come in");
    return {{"id", n->id}, {"action", n->action}, {"title", wf::boxTitle(m_flow, *n)}, {"group", a->group}, {"groupName", groupName}, {"fx", fx},
            {"help", a->help}, {"advanced", a->advanced}, {"isStart", n->action == QLatin1String("start")}, {"fields", fields},
            {"kindIn", a->in}, {"kindOut", wf::kindOut(m_flow, n->id)},
            {"tries", n->set.value(QStringLiteral("tries"), 0).toInt()}, {"tryWait", n->set.value(QStringLiteral("tryWait"), 10).toDouble()},
            {"errWired", [&] { for (const wf::Wire &w : m_flow.wires) if (w.from == n->id && w.out == wf::kErrPort) return true; return false; }()},
            {"session", a->session}};
}

// ---- changes ------------------------------------------------------------------------------------

bool Editor::edit(const std::function<bool(wf::Flow &)> &change, bool startersToo, bool timesChanged)
{
    if (!valid()) return false;
    if (m_viewOnly) { emit message(tr("It’s view only until you allow it.")); return false; }
    wf::Flow before = m_flow;
    if (!change(m_flow)) { m_flow = before; return false; }
    m_undo.append(before);
    if (m_undo.size() > 60) m_undo.removeFirst();
    save(startersToo, timesChanged);
    rebuild();
    emit changed();
    emit selectionChanged();
    return true;
}

void Editor::save(bool startersToo, bool timesChanged)
{
    QString err;
    if (!wf::saveAllowed(m_flow, &err)) { emit message(err); return; }
    if (startersToo) applyStartersLater(timesChanged);
}

QString Editor::addNode(const QString &action, double x, double y)
{
    const wf::Action *a = wf::action(action);
    if (!a || action == QLatin1String("start")) return {};
    QString id;
    edit([&](wf::Flow &f) {
        id = f.newNodeId();
        f.nodes.append({id, action, QPointF(qMax(0.0, x), qMax(0.0, y)), {}});
        return true;
    });
    if (!id.isEmpty()) setSelected(id);
    return id;
}

void Editor::moveNode(const QString &id, double x, double y)
{
    const wf::Node *n = m_flow.node(id);
    if (!n || (qFuzzyCompare(n->pos.x(), x) && qFuzzyCompare(n->pos.y(), y))) return;
    edit([&](wf::Flow &f) { f.node(id)->pos = QPointF(qMax(0.0, x), qMax(0.0, y)); return true; });
}

void Editor::removeNode(const QString &id)
{
    const wf::Node *n = m_flow.node(id);
    if (!n || n->action == QLatin1String("start")) return;
    edit([&](wf::Flow &f) {
        f.wires.erase(std::remove_if(f.wires.begin(), f.wires.end(), [&](const wf::Wire &w) { return w.from == id || w.to == id; }), f.wires.end());
        f.nodes.erase(std::remove_if(f.nodes.begin(), f.nodes.end(), [&](const wf::Node &x) { return x.id == id; }), f.nodes.end());
        return true;
    });
    if (m_selected == id) setSelected({});
}

QVariantMap Editor::checkWire(const QString &from, int out, const QString &to) const
{
    QString suggest;
    const QString why = wf::canConnect(m_flow, {from, out, to}, &suggest);
    const wf::Action *s = wf::action(suggest);
    return {{"ok", why.isEmpty()}, {"why", why}, {"suggest", suggest}, {"suggestTitle", s ? s->title : QString()}};
}

QVariantMap Editor::connectWire(const QString &from, int out, const QString &to)
{
    QVariantMap r = checkWire(from, out, to);
    if (r.value("ok").toBool()) edit([&](wf::Flow &f) { f.wires.append({from, out, to}); return true; });
    return r;
}

void Editor::disconnectWire(const QString &from, int out, const QString &to)
{
    edit([&](wf::Flow &f) { return f.wires.removeAll(wf::Wire{from, out, to}) > 0; });
}

QString Editor::insertBetween(const QString &from, int out, const QString &to, const QString &action)
{
    const wf::Node *a = m_flow.node(from), *b = m_flow.node(to);
    if (!a || !b || !wf::action(action)) return {};
    QString id;
    edit([&](wf::Flow &f) {
        id = f.newNodeId();
        const QPointF mid((a->pos.x() + b->pos.x()) / 2, (a->pos.y() + b->pos.y()) / 2 + 40);
        f.nodes.append({id, action, mid, {}});
        f.wires.removeAll(wf::Wire{from, out, to});
        if (!wf::canConnect(f, {from, out, id}).isEmpty()) return false;
        f.wires.append({from, out, id});
        if (!wf::canConnect(f, {id, 0, to}).isEmpty()) return false;
        f.wires.append({id, 0, to});
        return true;
    });
    return id;
}

QString Editor::addAfter(const QString &from, int out, const QString &action, double x, double y)
{
    if (!m_flow.node(from) || !wf::action(action)) return {};
    QString id;
    const bool ok = edit([&](wf::Flow &f) {
        id = f.newNodeId();
        f.nodes.append({id, action, QPointF(qMax(0.0, x), qMax(0.0, y)), {}});
        if (!wf::canConnect(f, {from, out, id}).isEmpty()) return false;
        f.wires.append({from, out, id});
        return true;
    });
    if (ok) setSelected(id);
    return ok ? id : QString();
}

QVariantList Editor::actionsTaking(const QString &kind) const
{
    QVariantList out;
    for (const QString &id : wf::actionsTaking(kind)) {
        const wf::Action *a = wf::action(id);
        out.append(QVariantMap{{"id", id}, {"title", a->title}, {"group", a->group}, {"advanced", a->advanced}});
    }
    return out;
}

QString Editor::kindOut(const QString &nodeId) const { return wf::kindOut(m_flow, nodeId); }

void Editor::setSetting(const QString &nodeId, const QString &key, const QVariant &value)
{
    const wf::Node *n = m_flow.node(nodeId);
    if (!n || wf::withDefaults(*n).value(key) == value) return;
    // The start's "takes" changes what the desktop icon takes: starters too
    const bool starters = n->action == QLatin1String("start");
    edit([&](wf::Flow &f) { f.node(nodeId)->set.insert(key, value); return true; }, starters);
}

void Editor::tidy()
{
    // Columns by the longest way from the start; in each column, boxes in the
    // order of the boxes that feed them (an If's yes above its no)
    edit([&](wf::Flow &f) {
        const wf::Node *st = f.start();
        if (!st) return false;
        QHash<QString, int> depth{{st->id, 0}};
        for (int round = 0; round < f.nodes.size(); ++round)
            for (const wf::Wire &w : f.wires)
                if (depth.contains(w.from) && depth.value(w.to, -1) < depth.value(w.from) + 1) depth.insert(w.to, depth.value(w.from) + 1);
        int maxDepth = 0;
        for (int d : std::as_const(depth)) maxDepth = qMax(maxDepth, d);
        QHash<QString, double> rank;   // where a box sits in its column, from its feeders
        QList<QStringList> cols(maxDepth + 2);
        for (const wf::Node &n : f.nodes) cols[depth.contains(n.id) ? depth.value(n.id) : maxDepth + 1].append(n.id);
        rank.insert(st->id, 0);
        for (int c = 0; c < cols.size(); ++c) {
            for (const QString &id : cols.at(c)) {
                if (rank.contains(id)) continue;
                double sum = 0;
                int k = 0;
                for (const wf::Wire &w : f.wiresInto(id))
                    if (rank.contains(w.from)) { sum += rank.value(w.from) + (w.out == 1 ? 0.5 : -0.25); ++k; }
                rank.insert(id, k ? sum / k : 1000 + c);
            }
            std::stable_sort(cols[c].begin(), cols[c].end(), [&](const QString &a, const QString &b) { return rank.value(a) < rank.value(b); });
            for (int i = 0; i < cols.at(c).size(); ++i) rank.insert(cols.at(c).at(i), i - (cols.at(c).size() - 1) / 2.0);
        }
        int tallest = 1;
        for (const QStringList &c : std::as_const(cols)) tallest = qMax(tallest, int(c.size()));
        const double midY = 60 + (tallest - 1) * kStepY / 2;
        for (int c = 0; c < cols.size(); ++c)
            for (int i = 0; i < cols.at(c).size(); ++i) {
                const double y = midY + (i - (cols.at(c).size() - 1) / 2.0) * kStepY;
                f.node(cols.at(c).at(i))->pos = QPointF(40 + c * kStepX, y);
            }
        // Notes: above the boxes, left to right
        double nx = 40;
        for (wf::Note &n : f.notes) { n.pos = QPointF(nx, qMax(0.0, midY - (tallest + 1) * kStepY / 2 - 40)); nx += n.width + 20; }
        return true;
    });
}

void Editor::undo()
{
    if (m_undo.isEmpty() || m_viewOnly) return;
    m_flow = m_undo.takeLast();
    save(true, true);
    rebuild();
    emit changed();
    emit selectionChanged();
}

void Editor::setName(const QString &name)
{
    const QString n = name.simplified().left(120);
    if (n.isEmpty() || n == m_flow.name) return;
    edit([&](wf::Flow &f) { f.name = n; return true; }, true);
}

void Editor::setHue(const QString &hue)
{
    edit([&](wf::Flow &f) { f.hue = hue; return true; });
}

QString Editor::setStarter(const QString &kind, bool on, const QVariantMap &set)
{
    static const QStringList kinds{"shortcut", "search", "files", "drop", "terminal", "folder", "usb", "phone", "wifi", "vpn", "online", "wake", "login", "arrive",
                                   "times", "hook"};
    if (!kinds.contains(kind)) return tr("Zirah doesn’t know that starter.");
    if (on && kind == QLatin1String("shortcut")) {
        const QString keys = set.value("keys").toString().trimmed();
        if (keys.isEmpty()) return tr("Press the keys for it.");
        if (!keys.contains(u'+') || keys.endsWith(u'+')) return tr("Use Super or Ctrl with another key, like Super+Alt+T.");
        // As the shell has it (src/shell/workflowbridge.cpp): Super, or Ctrl
        // and Alt together, never the lock's or the computer's own; keys the
        // desktop already uses the shell turns down when it sees them
        const QStringList parts = keys.split(u'+');
        const bool super = parts.contains(QLatin1String("Super")), ctrlAlt = parts.contains(QLatin1String("Ctrl")) && parts.contains(QLatin1String("Alt"));
        if (!super && !ctrlAlt) return tr("Use Super with it, or Ctrl and Alt together, like Super+Alt+T: other keys belong to apps.");
        if (keys == QLatin1String("Super+L")) return tr("Super+L locks the screen: pick other keys.");
        static const QRegularExpression fkey(QStringLiteral("^F\\d+$"));
        if (!super && fkey.match(parts.last()).hasMatch()) return tr("Ctrl+Alt with a function key is the computer’s own: pick other keys.");
    }
    if (on && kind == QLatin1String("times")) {
        const QVariantMap c = checkWhen(set.value("when").toString());
        if (!c.value("ok").toBool()) return c.value("why").toString();
    }
    if (on && kind == QLatin1String("folder") && set.value("folder").toString().trimmed().isEmpty()) return tr("Choose the folder to watch.");
    // A web hook's secret is there before the agent sees the workflow change
    if (on && kind == QLatin1String("hook") && wf::hookSecret(m_flow.id, true).isEmpty()) return tr("Zirah couldn’t keep the hook’s secret.");
    edit([&](wf::Flow &f) {
        for (int i = 0; i < f.starters.size(); ++i)
            if (f.starters.at(i).kind == kind) { f.starters.removeAt(i); break; }
        if (on) f.starters.append({kind, set});
        // The start box shows the first one: keep them in the canvas's order
        std::stable_sort(f.starters.begin(), f.starters.end(), [&](const wf::Starter &a, const wf::Starter &b) { return kinds.indexOf(a.kind) < kinds.indexOf(b.kind); });
        return true;
    }, true, kind == QLatin1String("times"));
    if (!on && kind == QLatin1String("hook")) wf::forgetHook(m_flow.id);
    emit hookChanged();
    return {};
}

QVariantMap Editor::hook() const
{
    if (!valid() || !m_flow.hasStarter(QStringLiteral("hook"))) return {};
    const QString secret = wf::hookSecret(m_flow.id);
    if (secret.isEmpty()) return {};
    const QString url = wf::hookAddress(m_flow.id);
    return {{"url", url}, {"secret", secret},
            {"example", QStringLiteral("curl -H 'Authorization: Bearer %1' --data-binary @- %2").arg(secret, url)}};
}

QString Editor::newHookSecret()
{
    if (!valid()) return {};
    wf::forgetHook(m_flow.id);
    const QString s = wf::hookSecret(m_flow.id, true);
    emit hookChanged();
    return s.isEmpty() ? tr("Zirah couldn’t keep the hook’s secret.") : QString();
}

QVariantMap Editor::checkWhen(const QString &words) const
{
    QString understood;
    const QString why = wf::checkWhen(words, &understood);
    return {{"ok", why.isEmpty()}, {"why", why}, {"understood", understood}};
}

QString Editor::addNote(double x, double y)
{
    QString id;
    edit([&](wf::Flow &f) {
        for (int i = 1;; ++i) {
            id = QStringLiteral("note%1").arg(i);
            bool taken = false;
            for (const wf::Note &n : f.notes) taken |= n.id == id;
            if (!taken) break;
        }
        f.notes.append({id, QPointF(x, y), 280, QString()});
        return true;
    });
    return id;
}

void Editor::setNote(const QString &id, const QString &text)
{
    edit([&](wf::Flow &f) {
        for (wf::Note &n : f.notes)
            if (n.id == id) { if (n.text == text) return false; n.text = text.left(1000); return true; }
        return false;
    });
}

void Editor::moveNote(const QString &id, double x, double y)
{
    edit([&](wf::Flow &f) {
        for (wf::Note &n : f.notes)
            if (n.id == id) { n.pos = QPointF(qMax(0.0, x), qMax(0.0, y)); return true; }
        return false;
    });
}

void Editor::removeNote(const QString &id)
{
    edit([&](wf::Flow &f) {
        const auto before = f.notes.size();
        f.notes.erase(std::remove_if(f.notes.begin(), f.notes.end(), [&](const wf::Note &n) { return n.id == id; }), f.notes.end());
        return f.notes.size() != before;
    });
}

// ---- trying and running -------------------------------------------------------------------------

void Editor::clearTry()
{
    if (m_tryProc) { m_tryProc->kill(); m_tryProc->deleteLater(); m_tryProc = nullptr; }
    if (!m_tryDir.isEmpty()) QDir(m_tryDir).removeRecursively();
    m_tryDir.clear();
    m_try.clear();
    emit tryChanged();
}

void Editor::tryWith(const QString &path)
{
    if (!valid() || !QFileInfo(path).isFile()) return;
    clearTry();
    m_tryDir = wf::workRoot() + QStringLiteral("/try-") + QString::number(QRandomGenerator::global()->generate64(), 36);
    QDir().mkpath(m_tryDir);
    m_tryProc = new QProcess(this);
    const QString file = QFileInfo(path).fileName();
    connect(m_tryProc, &QProcess::finished, this, [this, file, path](int code, QProcess::ExitStatus) {
        const QByteArray out = m_tryProc->readAllStandardOutput();
        m_tryProc->deleteLater();
        m_tryProc = nullptr;
        const QJsonObject o = QJsonDocument::fromJson(out.trimmed().split('\n').value(out.trimmed().split('\n').size() - 1)).object();
        if (o.isEmpty()) {
            m_try = {{"ok", false}, {"why", tr("Trying it didn’t work (code %1).").arg(code)}, {"file", file}};
        } else {
            const wf::RunResult r = wf::RunResult::fromJson(o);
            QVariantMap nodes;
            for (const wf::NodeResult &n : r.nodes)
                nodes.insert(n.id, QVariantMap{{"in", n.in}, {"out", n.out}, {"no", n.no}, {"error", n.error}, {"notes", n.notes}, {"samples", n.samples}});
            m_try = {{"ok", r.ok}, {"why", r.why}, {"stoppedAt", r.stoppedAt}, {"file", file}, {"path", path},
                     {"size", QFileInfo(path).size()}, {"nodes", nodes}, {"skipped", r.skipped}};
        }
        emit tryChanged();
    });
    m_tryProc->start(runner(), {QStringLiteral("--try"), QStringLiteral("--json"), QStringLiteral("--quiet"), QStringLiteral("--work"), m_tryDir, m_flow.id, path});
    emit tryChanged();
}

void Editor::runNow(const QStringList &files)
{
    if (!valid() || m_runProc) return;
    if (m_viewOnly) { emit message(tr("It’s view only until you allow it.")); return; }
    m_runProc = new QProcess(this);
    m_runProc->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(m_runProc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        m_runProc->deleteLater();
        m_runProc = nullptr;
        refreshRuns();
        const QVariantMap last = m_runs.value(0).toMap();
        if (code == 0) emit message(tr("Done: %1").arg(last.value("filesText").toString()));
        else if (!last.isEmpty()) emit message(tr("It didn’t finish: %1").arg(last.value("why").toString()));
        emit runsChanged();
    });
    QStringList args{QStringLiteral("--by"), QStringLiteral("you"), QStringLiteral("--quiet"), m_flow.id};
    args += files;
    m_runProc->start(runner(), args);
    emit runsChanged();
}

void Editor::runAgain(const QString &runId)
{
    if (!valid() || m_runProc || m_viewOnly) return;
    m_runProc = new QProcess(this);
    m_runProc->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(m_runProc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        m_runProc->deleteLater();
        m_runProc = nullptr;
        refreshRuns();
        const QVariantMap last = m_runs.value(0).toMap();
        emit message(code == 0 ? tr("Done: it carried on from where it stopped.") : tr("It still didn’t finish: %1").arg(last.value("why").toString()));
        emit runsChanged();
    });
    m_runProc->start(runner(), {QStringLiteral("--again"), runId, QStringLiteral("--quiet"), m_flow.id});
    emit runsChanged();
}

void Editor::refreshRuns()
{
    m_runs.clear();
    if (!valid()) { emit runsChanged(); return; }
    for (const wf::RunResult &r : wf::runsOf(m_flow.id, 30)) {
        QVariantMap nodes;
        int failed = 0;
        QString failedAt;   // the first box where something didn't work, caught by its red plug
        for (const wf::NodeResult &n : r.nodes) {
            nodes.insert(n.id, QVariantMap{{"in", n.in}, {"out", n.out}, {"no", n.no}, {"failed", n.failed}, {"tries", n.tries}, {"ms", n.ms},
                                           {"error", n.error}, {"code", n.code}, {"notes", n.notes}});
            failed += n.failed;
            if (n.failed > 0 && failedAt.isEmpty()) failedAt = n.id;
        }
        const wf::Node *failedNode = m_flow.node(failedAt);
        const wf::Node *stop = m_flow.node(r.stoppedAt);
        const bool kept = !r.keep.isEmpty() && QFileInfo(r.keep).isDir();
        m_runs.append(QVariantMap{{"run", r.runId}, {"at", r.at}, {"when", words::when(r.at, false)}, {"by", r.by}, {"byText", words::byText(r.by)},
                                  {"files", r.files}, {"filesText", words::filesText(r.files)}, {"ok", r.ok}, {"why", r.why}, {"stoppedAt", r.stoppedAt},
                                  {"stoppedTitle", stop ? wf::boxTitle(m_flow, *stop) : QString()}, {"kept", kept}, {"nodes", nodes},
                                  {"took", words::duration(r.ended - r.at)}, {"outputs", r.outputs}, {"failed", failed}, {"failedAt", failedAt},
                                  {"failedTitle", failedNode ? wf::boxTitle(m_flow, *failedNode) : QString()}});
    }
    emit runsChanged();
}

bool Editor::needsFilesToRun() const
{
    const wf::Node *st = m_flow.start();
    return !st || wf::withDefaults(*st).value("from").toString().trimmed().isEmpty();
}

// ---- run settings and sharing --------------------------------------------------------------------

void Editor::setMode(const QString &mode)
{
    if (mode != QLatin1String("one") && mode != QLatin1String("queue") && mode != QLatin1String("restart")) return;
    edit([&](wf::Flow &f) {
        if (f.mode() == mode) return false;
        f.options.insert(QStringLiteral("mode"), mode);
        return true;
    });
}

QVariantMap Editor::sharePreview() const
{
    const wf::Flow shared = wf::sharedCopy(m_flow);
    QVariantList questions;
    for (const wf::Question &q : shared.questions) questions.append(QVariantMap{{"text", q.text}, {"was", q.was}, {"type", q.type}});
    const QByteArray bytes = QJsonDocument(shared.toJson()).toJson(QJsonDocument::Indented);
    return {{"questions", questions}, {"hook", m_flow.hasStarter(QStringLiteral("hook"))}, {"commands", wf::hasCommands(m_flow)},
            {"size", bytes.size()}, {"file", fileNameFor(m_flow.name)}};
}

QString Editor::fileNameFor(const QString &name)
{
    QString n = name.simplified().left(80);
    for (QChar &c : n)
        if (c == u'/' || c == u'\\' || c == u':' || c.unicode() < 32) c = u'-';
    if (n.isEmpty() || n.startsWith(u'.')) n.prepend(QStringLiteral("workflow"));
    return n + QStringLiteral(".fxflow");
}

QString Editor::shareTo(const QString &how, const QString &folder)
{
    if (!valid()) return tr("Open a workflow first.");
    if (how == QLatin1String("text")) {
        const wf::Flow shared = wf::sharedCopy(m_flow);
        if (QClipboard *c = QGuiApplication::clipboard()) c->setText(QString::fromUtf8(QJsonDocument(shared.toJson()).toJson(QJsonDocument::Indented)));
        emit message(tr("Copied: paste it to whoever it’s for. It arrives view only."));
        return {};
    }
    QString dir = folder;
    if (how == QLatin1String("nearby")) {
        dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/share");
        QDir().mkpath(dir);
    }
    if (dir.isEmpty() || !QFileInfo(dir).isDir()) return tr("Choose a folder for it.");
    QString path = dir + u'/' + fileNameFor(m_flow.name);
    for (int i = 2; how == QLatin1String("file") && QFileInfo::exists(path) && i < 100; ++i)
        path = dir + u'/' + fileNameFor(m_flow.name + QStringLiteral(" %1").arg(i));
    const QString why = wf::exportFlow(m_flow, path);
    if (!why.isEmpty()) return why;
    if (how == QLatin1String("nearby")) {
        if (!QProcess::startDetached(QStringLiteral("/usr/bin/zirah-nearby"), {QStringLiteral("--send"), path})) return tr("Nearby Share didn’t open.");
        return {};
    }
    emit message(tr("Saved as %1").arg(QFileInfo(path).fileName()));
    return {};
}

// ---- from someone else ---------------------------------------------------------------------------

QString Editor::allow()
{
    QString err;
    if (!wf::allow(m_flow.id, &err)) return err;
    m_viewOnly = false;
    applyStartersLater(true);
    rebuild();
    emit changed();
    return {};
}

QVariantList Editor::questions() const
{
    QVariantList out;
    for (int i = 0; i < m_flow.questions.size(); ++i) {
        const wf::Question &q = m_flow.questions.at(i);
        out.append(QVariantMap{{"index", QString::number(i)}, {"text", q.text}, {"type", q.type}, {"was", q.was},
                               {"answer", q.type == QLatin1String("folder") ? QVariant(wf::localFolder(q.was.toString())) : q.was}});
    }
    return out;
}

QString Editor::allowWith(const QVariantMap &answers, bool withoutCommands)
{
    if (!valid()) return {};
    wf::Flow f = m_flow;
    wf::answerQuestions(f, answers);
    if (withoutCommands) f = wf::withoutCommands(f);
    QString err;
    if (!wf::saveAllowed(f, &err)) return err;
    m_flow = f;
    m_viewOnly = false;
    applyStartersLater(true);
    rebuild();
    emit changed();
    emit selectionChanged();
    return {};
}

QString Editor::removeCommandsAndAllow()
{
    m_flow = wf::withoutCommands(m_flow);
    QString err;
    if (!wf::saveAllowed(m_flow, &err)) return err;
    m_viewOnly = false;
    applyStartersLater(true);
    rebuild();
    emit changed();
    emit selectionChanged();
    return {};
}
