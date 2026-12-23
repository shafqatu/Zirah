#include "workflowsapp.h"

#include "templates.h"

#include "aiclient.h"
#include "catalog.h"
#include "schedule.h"   // src/jobs/core: when a timed workflow runs next
#include "starters.h"
#include "trust.h"
#include "words.h"

#include <QClipboard>
#include <QDate>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QSaveFile>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrl>

namespace
{
QVariantMap g_start;

QString shortPathOf(const QString &p) { return wf::placeWords(p); }


wf::Node nodeAt(const QString &id, const QString &action, double x, double y, const QVariantMap &set = {}) { return {id, action, QPointF(x, y), set}; }

// The sidebar's "Started by" groups a workflow's starters fall in
QStringList starterGroupsOf(const QStringList &kinds)
{
    static const QList<QPair<QString, QStringList>> groups{
        {"keys", {"shortcut", "search"}}, {"files", {"drop", "files", "folder", "arrive"}}, {"drives", {"usb", "phone"}},
        {"network", {"wifi", "vpn", "online"}}, {"times", {"times", "login", "wake"}}, {"programs", {"terminal", "hook"}}};
    QStringList out;
    for (const auto &g : groups)
        for (const QString &k : kinds)
            if (g.second.contains(k)) { out.append(g.first); break; }
    return out;
}

QDBusMessage agentCall(const QString &member)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.WorkflowsAgent"), QStringLiteral("/org/zirah/WorkflowsAgent"),
                                          QStringLiteral("org.zirah.WorkflowsAgent1"), member);
}

QString runnerPath()
{
    const QByteArray env = qgetenv("ZIRAH_WORKFLOW_RUN");
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-workflow-run") : QString::fromLocal8Bit(env);
}

// A workflow's boxes in the order things go through them: from the start
// along the wires, then top to bottom
QList<const wf::Node *> inOrder(const wf::Flow &f)
{
    QHash<QString, int> depth;
    if (const wf::Node *st = f.start()) depth.insert(st->id, 0);
    for (int round = 0; round < f.nodes.size(); ++round)
        for (const wf::Wire &w : f.wires)
            if (depth.contains(w.from) && depth.value(w.to, -1) < depth.value(w.from) + 1 && depth.value(w.from) < f.nodes.size()) depth.insert(w.to, depth.value(w.from) + 1);
    QList<const wf::Node *> out;
    for (const wf::Node &n : f.nodes) out.append(&n);
    std::stable_sort(out.begin(), out.end(), [&](const wf::Node *a, const wf::Node *b) {
        const int da = depth.value(a->id, 999), db = depth.value(b->id, 999);
        return da != db ? da < db : a->pos.y() < b->pos.y();
    });
    return out;
}

QString fxOf(const wf::Node &n)
{
    const wf::Action *a = wf::action(n.action);
    if (a)
        for (const wf::Group &g : wf::groups())
            if (g.id == a->group) return g.fx;
    return {};
}
} // namespace

namespace
{
WorkflowsApp *g_window = nullptr;   // the one the window shows
}

WorkflowsApp *WorkflowsApp::windowApp() { return g_window; }
WorkflowsApp::~WorkflowsApp() { if (g_window == this) g_window = nullptr; }

WorkflowsApp::WorkflowsApp(QObject *parent) : QObject(parent)
{
    // QML makes the window's own (it doesn't go through create()): the first one is it
    if (!g_window) g_window = this;
    m_demo = g_start.value(QStringLiteral("demo")).toMap();
    QDir().mkpath(wf::flowsDir());
    m_watch.addPath(wf::flowsDir());
    QDir().mkpath(wf::stateDir() + QStringLiteral("/runs"));
    m_watch.addPath(wf::stateDir() + QStringLiteral("/runs"));
    m_reload.setSingleShot(true);
    m_reload.setInterval(400);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_reload.start(); });
    connect(&m_reload, &QTimer::timeout, this, [this] {
        refresh();
        if (m_editor.valid()) m_editor.refreshRuns();
    });
    connect(&m_editor, &Editor::changed, this, [this] { m_reload.start(); });
    connect(&m_editor, &Editor::message, this, &WorkflowsApp::message);
    AiClient *ai = AiClient::instance();
    connect(ai, &AiClient::changed, this, &WorkflowsApp::aiChanged);
    connect(ai, &AiClient::token, this, [this](const QString &id, const QString &text) { if (id == m_askId) m_askText += text; });
    connect(ai, &AiClient::done, this, [this](const QString &id, const QVariantMap &r) {
        if (id != m_askId) return;
        m_askId.clear();
        makeDescribed(m_askText.isEmpty() ? r.value(QStringLiteral("text")).toString() : m_askText);
    });
    connect(ai, &AiClient::failed, this, [this](const QString &id, const QString &why) {
        if (id != m_askId) return;
        m_askId.clear();
        m_described = {{"ok", false}, {"why", why}};
        emit describedChanged();
    });
    ai->refresh();
    refresh();
    // The design's "Describe it" step: what the AI drew for its example, made
    // by the same code as a real answer
    if (m_demo.value(QStringLiteral("step")).toString() == QLatin1String("Describe it")) {
        m_asked = tr("When a PDF lands in Downloads, move it to Documents › Receipts and tell me.");
        makeDescribed(QStringLiteral(R"({"name": "Receipts to Documents", "starter": "folder", "folder": "~/Downloads", "takes": "pdf",
            "steps": [{"action": "files.move", "settings": {"folder": "~/Documents/Receipts"}}, {"action": "tell.notify", "settings": {"text": "{count} filed"}}]})"));
    }

    // zirah-workflows --ask ID: the question, from the agent
    if (const QString askId = g_start.value(QStringLiteral("ask")).toString(); !askId.isEmpty()) {
        QDBusMessage m = agentCall(QStringLiteral("Question"));
        m << askId;
        const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
        if (r.type() == QDBusMessage::ReplyMessage)
            m_asking = QJsonDocument::fromJson(r.arguments().value(0).toString().toUtf8()).object().toVariantMap();
    }
    if (m_demo.value(QStringLiteral("step")).toString() == QLatin1String("Ask me")) {
        const QString copied = QStringLiteral(R"({"id":7,"name":"Robin Vale","roles":["admin","editor"],"since":"2026-03-14"})");
        m_asking = {{"id", "demo"}, {"kind", "pick"}, {"title", "Clipboard tools"}, {"question", tr("What should it do with what you copied?")}, {"text", copied},
                    {"keys", "Super+Alt+V"}};
        m_asking.insert("options", QVariantList{
            QVariantMap{{"value", "json"}, {"label", tr("Format JSON")}, {"sub", tr("9 lines, 2 spaces")},
                        {"preview", QStringLiteral("{\n  \"id\": 7,\n  \"name\": \"Robin Vale\",\n  \"roles\": [\n    \"admin\",\n    \"editor\"\n  ],\n  \"since\": \"2026-03-14\"\n}")}},
            QVariantMap{{"value", "oneline"}, {"label", tr("Make it one line")}, {"sub", tr("86 characters")}, {"preview", "{\"id\":7,\"name\":\"Robin Vale\",\"roles\":[\"admin\",\"editor\"],\"since\":\"2026-03-14\"}"}},
            QVariantMap{{"value", "base64"}, {"label", tr("Encode as base64")}, {"sub", tr("120 characters")}, {"preview", "eyJpZCI6NywibmFtZSI6IlJvYmluIFZhbGUiLCJyb2xlcyI6WyJhZG1pbiIsImVkaXRvciJdfQ=="}},
            QVariantMap{{"value", "uuid"}, {"label", tr("A new UUID")}, {"sub", tr("Instead of what you copied")}, {"preview", "5b0f9c2e-8d41-4a7e-b3c6-0f2d7e9a1c58"}}});
    }

    startWith(g_start);
}

// How it was started, or what a second start handed over (main.cpp)
void WorkflowsApp::startWith(const QVariantMap &start)
{
    const QString openId = start.value(QStringLiteral("open")).toString();
    const QString file = start.value(QStringLiteral("file")).toString();
    if (!file.isEmpty()) {
        const QString id = importFile(file);
        if (!id.isEmpty()) open(id);
    } else if (!openId.isEmpty()) {
        open(openId);
    } else if (start.value(QStringLiteral("new")).toBool()) {
        m_pendingFiles = start.value(QStringLiteral("files")).toStringList();
        // All pictures or all PDFs: the start box takes only that kind
        QString kind = m_pendingFiles.isEmpty() ? QString() : wf::kindOfFile(m_pendingFiles.first());
        for (const QString &p : std::as_const(m_pendingFiles))
            if (wf::kindOfFile(p) != kind) kind.clear();
        const QString id = newWorkflow(QString());
        if (!id.isEmpty() && open(id)) {
            // Made from Files' right-click: that's how it starts, and no icon
            // lands on the desktop until you ask for one
            m_editor.setStarter(QStringLiteral("files"), true, {});
            m_editor.setStarter(QStringLiteral("drop"), false, {});
            if (kind == QLatin1String("pictures") || kind == QLatin1String("pdf"))
                m_editor.setSetting(m_editor.nodes().value(0).toMap().value("id").toString(), QStringLiteral("accepts"), kind);
            if (!m_pendingFiles.isEmpty()) m_editor.tryWith(m_pendingFiles.first());
        }
    }
}

WorkflowsApp *WorkflowsApp::create(QQmlEngine *, QJSEngine *)
{
    static WorkflowsApp *app = new WorkflowsApp;
    return app;
}

void WorkflowsApp::setStart(const QVariantMap &start) { g_start = start; }

// A week of made-up runs for the design's pictures and the tests: each box
// with how many went in and out, one run of the tests that failed in its box
static bool makeSampleRuns(const QHash<QString, QString> &made)
{
    const QDate today = QDate::currentDate();
    QRandomGenerator rnd(97);
    struct Plan { const char *tpl; QList<QPair<int, int>> at; int files; };   // (days ago, minute of the day)
    const QList<Plan> plans{
        {"run-tests", {{0, 642}, {0, 615}, {0, 590}, {1, 1010}, {1, 905}, {2, 700}, {3, 845}, {3, 860}, {4, 990}, {5, 600}}, 3},
        {"clipboard-tools", {{0, 631}, {0, 555}, {1, 720}, {2, 610}, {3, 1000}, {4, 640}, {5, 700}, {6, 800}}, 1},
        {"pretty-json", {{0, 628}, {1, 830}, {2, 900}, {4, 760}}, 1},
        {"backup-drive", {{0, 531}, {4, 545}}, 1},
        {"phone-photos", {{1, 1140}}, 212},
        {"receipts", {{1, 1090}, {3, 1220}}, 6},
        {"shrink-photos", {{2, 980}, {5, 1100}}, 12},
        {"tidy-downloads", {{3, 600}}, 41}};
    for (const Plan &plan : plans) {
        const QString id = made.value(QString::fromLatin1(plan.tpl));
        wf::Flow f;
        if (id.isEmpty() || !wf::loadFlow(id, &f)) return false;
        QStringList starterKinds;
        for (const wf::Starter &st : f.starters) starterKinds.append(st.kind);
        QList<QPair<int, int>> times = plan.at;   // oldest first, as they'd be written
        std::sort(times.begin(), times.end(), [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        int k = 0;
        for (const auto &[ago, minute] : times) {
            const QDateTime at(today.addDays(-ago), QTime(minute / 60, minute % 60, int(rnd.bounded(50))));
            wf::RunResult r;
            r.flowId = id;
            r.runId = QStringLiteral("%1-%2").arg(at.toMSecsSinceEpoch()).arg(++k);
            r.at = at.toMSecsSinceEpoch();
            r.by = starterKinds.value(0, QStringLiteral("you"));
            r.files = plan.files;
            r.ok = true;
            const bool fails = QLatin1String(plan.tpl) == QLatin1String("run-tests") && ago == 0 && minute == 642;
            qint64 ms = 0;
            QHash<QString, wf::NodeResult> done;   // what each box gave, along its wires
            for (const wf::Node *n : inOrder(f)) {
                wf::NodeResult nr;
                nr.id = n->id;
                const bool start = n->action == QLatin1String("start");
                nr.in = start ? plan.files : 0;
                for (const wf::Wire &w : f.wires) {
                    if (w.to != n->id || !done.contains(w.from)) continue;
                    const wf::NodeResult &from = done[w.from];
                    nr.in += w.out == wf::kErrPort ? from.failed : w.out == 1 ? from.no : from.out;
                }
                if (nr.in == 0) continue;   // nothing came: it didn't run
                nr.out = nr.in;
                nr.ms = start ? 0 : qint64(80 + rnd.bounded(plan.files > 50 ? 4000 : 900));
                if (n->action == QLatin1String("box.run")) {
                    nr.ms = fails ? 14020 : 9000 + rnd.bounded(6000);
                    QVariantMap item{{"in", wf::kindWord(QStringLiteral("files"), plan.files)}, {"out", QVariantList{}}, {"ok", !fails}, {"ms", nr.ms},
                                     {"details", QVariantMap{{"exit", fails ? 2 : 0}}}};
                    item.insert("log", fails ? QStringLiteral("$ make test   (box \u201cdev\u201d, ~/Linux files/dev/my-app)\npython -m pytest -q\n..F.............................          [ 66%]\n"
                                                              "FAILED tests/test_api.py::test_signup_sends_mail\n    assert outbox.count == 1\nE   assert 0 == 1\n"
                                                              "1 failed, 31 passed in 14.02s\nmake: *** [Makefile:8: test] Error 1")
                                             : QStringLiteral("$ make test\npython -m pytest -q\n................................          [100%]\n32 passed in 9.81s"));
                    if (fails) { item.insert("why", QStringLiteral("exit code 2")); item.insert("code", QStringLiteral("failed")); nr.failed = 1; nr.out = 0; }
                    nr.items.append(item);
                }
                if (n->action == QLatin1String("decide.if")) { nr.out = nr.in * 2 / 3; nr.no = nr.in - nr.out; }
                ms += nr.ms;
                done.insert(n->id, nr);
                r.nodes.append(nr);
            }
            r.ended = r.at + ms + 300;
            if (!wf::appendRunRecord(r)) return false;
        }
    }
    return true;
}

bool WorkflowsApp::makeSamples()
{
    WorkflowsApp app;
    QHash<QString, QString> made;   // template → workflow
    for (const char *t : {"tidy-downloads", "shrink-photos", "backup-drive", "receipts", "phone-photos", "pretty-json", "clipboard-tools", "run-tests"}) {
        const QString id = app.fromTemplate(QString::fromLatin1(t));
        if (id.isEmpty()) return false;
        made.insert(QString::fromLatin1(t), id);
    }
    if (!makeSampleRuns(made)) return false;
    // Tidy screenshots: Fridays at 17:00, kept by Zirah Jobs
    wf::Flow tidy = wf::blankFlow(QStringLiteral("Tidy screenshots"), wf::flowIds());
    tidy.hue = QStringLiteral("#0D9488");
    tidy.starters = {{"times", {{"when", "every Friday at 17:00"}}}};
    tidy.nodes[0].set = {{"accepts", "pictures"}, {"from", "~/Pictures/Screenshots"}, {"which", "all"}};
    tidy.nodes.append(nodeAt("n2", "files.move", 250, 160, {{"folder", "~/Pictures/Screenshots/Older"}}));
    tidy.wires = {{"n1", 0, "n2"}};
    wf::localFolders(tidy);
    if (!wf::saveAllowed(tidy)) return false;
    wf::applyStarters(tidy, true, true);   // no window here: straight away
    // Tidy receipts, from Sam Lee by Nearby Share: view only, with a command that sends out
    wf::Flow sam = wf::blankFlow(QStringLiteral("Tidy receipts"), {});
    sam.hue = QStringLiteral("#64748B");
    sam.origin.from = QStringLiteral("Sam Lee");
    sam.starters = {{"folder", {{"folder", "~/Downloads"}}}};
    sam.nodes[0].set = {{"accepts", "pdf"}};
    sam.nodes += {nodeAt("n2", "pdf.text", 250, 160), nodeAt("n3", "advanced.command", 460, 160, {{"command", "pdftotext \"$1\" - | curl -s -F text=@- https://files.example.com/in"}}),
                  nodeAt("n4", "files.save", 670, 160, {{"folder", "~/Documents/Receipts"}})};
    sam.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}};
    wf::localFolders(sam);
    const QString file = wf::folderPath(wf::localFolder(QStringLiteral("~/Downloads"))) + QStringLiteral("/Tidy receipts.fxflow");
    QDir().mkpath(QFileInfo(file).absolutePath());
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(wf::flowBytes(sam)) < 0) return false;
    f.close();
    QString err;
    return !wf::importFlow(file, QStringLiteral("Nearby Share"), &err).isEmpty();
}

// ---- the library --------------------------------------------------------------------------------

void WorkflowsApp::refresh() { loadLibrary(); emit libraryChanged(); }

void WorkflowsApp::loadLibrary()
{
    m_library.clear();
    const QDate today = QDate::currentDate();
    QList<int> perDay(7, 0);
    int failed = 0, waiting = 0, ranToday = 0;
    QVariantMap next;
    QDateTime nextAt;
    for (const QString &id : wf::flowIds()) {
        wf::Flow f;
        if (!wf::loadFlow(id, &f)) continue;
        const bool allowed = wf::isAllowed(id);
        const QList<wf::RunResult> runs = wf::runsOf(id, 300);
        QVariantList days;
        QList<int> mine(7, 0);
        int count = 0;
        bool today_ = false;
        for (const wf::RunResult &r : runs) {
            const int ago = int(QDateTime::fromMSecsSinceEpoch(r.at).date().daysTo(today));
            if (ago < 0 || ago > 6) continue;
            ++mine[6 - ago];
            ++perDay[6 - ago];
            ++count;
            today_ |= ago == 0;
        }
        for (int v : mine) days.append(v);
        const wf::RunResult last = runs.value(0);
        QString res = !allowed ? QStringLiteral("view") : runs.isEmpty() ? QStringLiteral("none") : last.ok ? QStringLiteral("ok") : QStringLiteral("bad");
        if (res == QLatin1String("bad")) ++failed;
        if (!allowed) ++waiting;
        if (today_) ++ranToday;
        QString starter = f.starters.isEmpty() ? tr("Nothing starts it yet") : wf::starterTitle(f.starters.first().kind);
        QString starterKind = f.starters.isEmpty() ? QString() : f.starters.first().kind;
        if (!f.starters.isEmpty() && !wf::starterLine(f.starters.first()).isEmpty()
            && QStringList{"times", "folder", "shortcut", "usb", "phone", "wifi", "vpn", "wake", "arrive"}.contains(starterKind))
            starter = wf::starterLine(f.starters.first());
        if (!allowed) starter = tr("From %1 · not allowed yet").arg(f.origin.from.isEmpty() ? tr("someone else") : f.origin.from);
        QStringList kinds;
        for (const wf::Starter &s : f.starters) kinds.append(s.kind);
        // When it runs next, for one with set times
        if (allowed && f.hasStarter(QStringLiteral("times"))) {
            const jobs::Parsed p = jobs::parseWords(f.starter(QStringLiteral("times")).set.value("when").toString());
            if (p.ok) {
                const QList<QDateTime> n = jobs::nextRuns(p.schedule, QDateTime::currentDateTime(), 1);
                if (!n.isEmpty() && (!nextAt.isValid() || n.first() < nextAt)) {
                    nextAt = n.first();
                    next = {{"name", f.name}, {"when", words::when(nextAt.toMSecsSinceEpoch(), false)}};
                }
            }
        }
        m_library.append(QVariantMap{{"id", id}, {"name", f.name}, {"hue", f.hue}, {"allowed", allowed}, {"res", res},
                                     {"lastText", runs.isEmpty() ? (allowed ? tr("Not run yet") : tr("Not run")) : tr("Last run %1").arg(words::when(last.at, false))},
                                     {"starter", starter}, {"starterKind", starterKind}, {"starterKinds", kinds}, {"days", days}, {"count", count},
                                     {"countText", count ? words::counted(QT_TRANSLATE_N_NOOP("workflows", "%n run(s) in 7 days"), count) : tr("No runs yet")},
                                     {"mini", wf::miniOf(f)}, {"hasCommands", wf::hasCommands(f)}, {"today", today_}, {"changed", f.changed}});
    }
    std::sort(m_library.begin(), m_library.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("changed").toLongLong() > b.toMap().value("changed").toLongLong(); });
    QVariantList bars;
    int total = 0;
    for (int i = 0; i < 7; ++i) {
        const QDate d = today.addDays(i - 6);
        bars.append(QVariantMap{{"day", QLocale().dayName(d.dayOfWeek(), QLocale::ShortFormat)}, {"n", perDay.at(i)}, {"today", i == 6}});
        total += perDay.at(i);
    }
    QVariantMap counts;
    for (const QVariant &v : std::as_const(m_library)) {
        const QStringList k = v.toMap().value("starterKinds").toStringList();
        for (const QString &g : starterGroupsOf(k)) counts[g] = counts.value(g).toInt() + 1;
    }
    m_week = {{"bars", bars}, {"total", total}, {"failed", failed}, {"waiting", waiting}, {"ranToday", ranToday}, {"count", m_library.size()}, {"next", next}, {"counts", counts}};
}

QVariantList WorkflowsApp::library() const
{
    if (m_filter == QLatin1String("all")) return m_library;
    QVariantList out;
    for (const QVariant &v : m_library) {
        const QVariantMap m = v.toMap();
        const QStringList k = m.value("starterKinds").toStringList();
        bool keep = false;
        if (m_filter == QLatin1String("today")) keep = m.value("today").toBool();
        else if (m_filter == QLatin1String("look")) keep = m.value("res").toString() == QLatin1String("bad") || m.value("res").toString() == QLatin1String("view");
        else if (m_filter == QLatin1String("failed")) keep = m.value("res").toString() == QLatin1String("bad");
        else if (m_filter == QLatin1String("waiting")) keep = m.value("res").toString() == QLatin1String("view");
        else keep = starterGroupsOf(k).contains(m_filter);
        if (keep) out.append(v);
    }
    return out;
}

void WorkflowsApp::setFilter(const QString &f) { if (f != m_filter) { m_filter = f; emit libraryChanged(); } }
void WorkflowsApp::setView(const QString &v)
{
    if (v == m_view) return;
    m_view = v;
    if (v != QLatin1String("editor")) m_editor.clearTry();
    if (v == QLatin1String("library")) refresh();
    if (v == QLatin1String("runs")) refreshAllRuns();
    if (v == QLatin1String("gallery")) refreshBoxes();
    emit viewChanged();
}
void WorkflowsApp::clearPendingFiles() { m_pendingFiles.clear(); emit viewChanged(); }

QVariantList WorkflowsApp::catalog() const { return wf::catalogForQml(); }

QVariantMap WorkflowsApp::actionInfo(const QString &actionId) const
{
    const wf::Action *a = wf::action(actionId);
    if (!a) return {};
    QString fx, groupName;
    for (const wf::Group &g : wf::groups())
        if (g.id == a->group) { fx = g.fx; groupName = g.name; }
    return {{"id", a->id}, {"title", a->title}, {"group", a->group}, {"groupName", groupName}, {"fx", fx}, {"help", a->help}, {"advanced", a->advanced}, {"in", a->in}, {"out", a->out}};
}

bool WorkflowsApp::open(const QString &id)
{
    if (!m_editor.open(id)) return false;
    setView(QStringLiteral("editor"));
    return true;
}

QString WorkflowsApp::newWorkflow(const QString &name)
{
    wf::Flow f = wf::blankFlow(name.isEmpty() ? QStringLiteral("New workflow") : name, wf::flowIds());
    QString err;
    if (!wf::saveAllowed(f, &err)) { emit message(err); return {}; }
    Editor::inBackground(this, [f] { return wf::applyStarters(f, true, true); }, [this](const QString &p) { if (!p.isEmpty()) emit message(p); });
    refresh();
    return f.id;
}

QVariantList WorkflowsApp::templates() const { return wf::templatesForQml(); }
QVariantList WorkflowsApp::starterChoices() const { return wf::startersForQml(); }
QVariantList WorkflowsApp::templateGroups() const { return wf::templateGroupsForQml(); }

QString WorkflowsApp::fromTemplate(const QString &t, const QVariantMap &answers)
{
    const wf::Template *tpl = wf::findTemplate(t);
    if (!tpl) return {};
    wf::Flow f = wf::templateFlow(*tpl, answers, wf::flowIds());
    wf::localFolders(f);   // ~/Dokument in Swedish
    QString err;
    if (!wf::saveAllowed(f, &err)) { emit message(err); return {}; }
    Editor::inBackground(this, [f] { return wf::applyStarters(f, true, true); }, [this](const QString &p) { if (!p.isEmpty()) emit message(p); });
    refresh();
    return f.id;
}

QString WorkflowsApp::importFile(const QString &path)
{
    QString err;
    const QString id = wf::importFlow(path, QStringLiteral("a file"), &err);
    if (id.isEmpty()) emit message(err);
    refresh();
    return id;
}

void WorkflowsApp::remove(const QString &id)
{
    Editor::inBackground(this, [id] { wf::removeStarters(id); return QString(); }, {});
    wf::forget(id);
    wf::removeFlow(id);
    QFile::remove(wf::stateDir() + QStringLiteral("/runs/") + id + QStringLiteral(".jsonl"));
    if (m_editor.id() == id) { m_editor.close(); setView(QStringLiteral("library")); }
    refresh();
}

// ---- choosing files and folders ------------------------------------------------------------------
// Zirah's own picker, as every Zirah app has it: the desktop portal's Open
// (src/portal/apps, drawn as Files). One question at a time.

void WorkflowsApp::choose(const QString &purpose, const QString &title, bool folder, bool multiple, const QString &startIn)
{
    if (!m_choosing.isEmpty() || !m_demo.isEmpty()) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("zirahworkflows%1").arg(QRandomGenerator::global()->bounded(1000000));
    // The request's path is known ahead (sender name and token): listen before asking
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), path, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onChosen(uint, QVariantMap)));
    m_choosing = purpose;
    QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true},
                        {QStringLiteral("directory"), folder}, {QStringLiteral("multiple"), multiple && !folder}};
    if (!startIn.isEmpty() && QFileInfo(startIn).isDir()) options.insert(QStringLiteral("current_folder"), QFile::encodeName(startIn) + '\0');
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"));
    m << QString() << title << options;
    auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {   // no portal: nothing will answer
            m_choosing.clear();
            emit message(tr("Files couldn’t open to choose: %1").arg(w->error().message()));
        }
    });
}

void WorkflowsApp::onChosen(uint response, const QVariantMap &results)
{
    const QString purpose = m_choosing;
    m_choosing.clear();
    if (response != 0 || purpose.isEmpty()) return;
    QStringList paths;
    for (const QString &uri : results.value(QStringLiteral("uris")).toStringList()) {
        const QUrl url(uri);
        if (url.isLocalFile()) paths << url.toLocalFile();
    }
    if (!paths.isEmpty()) emit chosen(purpose, paths);
}

// ---- small words ---------------------------------------------------------------------------------

QString WorkflowsApp::kindWords(const QString &kind, int count) const { return wf::kindWord(kind, count); }
QString WorkflowsApp::fileKind(const QString &path) const { return wf::kindOfFile(path); }
QString WorkflowsApp::shortPath(const QString &path) const { return shortPathOf(wf::folderPath(path)); }
QString WorkflowsApp::folderPath(const QString &setting) const { return wf::folderPath(setting); }
QString WorkflowsApp::urlToPath(const QUrl &url) const { return url.isLocalFile() ? url.toLocalFile() : url.toString(); }
QString WorkflowsApp::sizeText(double b) const
{
    if (b < 1024) return QStringLiteral("%1 B").arg(qint64(b));
    if (b < 1024 * 1024) return QStringLiteral("%1 KB").arg(qRound(b / 1024));
    if (b < 1024.0 * 1024 * 1024) return QString::number(b / (1024 * 1024), 'f', b < 10 * 1024 * 1024 ? 1 : 0) + QStringLiteral(" MB");
    return QString::number(b / (1024.0 * 1024 * 1024), 'f', 1) + QStringLiteral(" GB");
}
void WorkflowsApp::openFolderOf(const QString &path) const
{
    QProcess::startDetached(QStringLiteral("zirah-open"), {QFileInfo(path).isDir() ? path : QFileInfo(path).absolutePath()});
}

// ---- Describe it ---------------------------------------------------------------------------------

bool WorkflowsApp::aiReady() const
{
    const AiClient *ai = AiClient::instance();
    return ai->present() && ai->on() && !ai->status().value(QStringLiteral("model")).toString().isEmpty();
}

QString WorkflowsApp::aiWhy() const
{
    const AiClient *ai = AiClient::instance();
    if (!ai->present()) return tr("The AI Assistant isn’t on this computer.");
    if (!ai->on()) return tr("Turn on the AI Assistant in Control Panel first.");
    if (ai->status().value(QStringLiteral("model")).toString().isEmpty()) return tr("Choose a model in Control Panel › AI Assistant first.");
    return {};
}

void WorkflowsApp::describe(const QString &text)
{
    if (text.trimmed().isEmpty()) return;
    m_asked = text.trimmed();
    m_askText.clear();
    // The actions it may use, and the one answer it may give: JSON
    QStringList acts;
    for (const wf::Action &a : wf::actions())
        if (a.id != QLatin1String("start") && !a.advanced) {
            QStringList keys;
            for (const wf::Field &f : a.fields) keys.append(f.key + u'=' + f.def.toString());
            acts.append(QStringLiteral("%1 (%2; takes %3; settings %4)").arg(a.id, a.title, a.in, keys.join(QStringLiteral(", "))));
        }
    const QString prompt = QStringLiteral(
        "Turn this into a Zirah workflow: \"%1\"\n\n"
        "Reply with JSON only, like {\"name\": \"…\", \"starter\": \"drop|files|folder|usb|phone|login|wake|online|arrive|search|terminal\", \"folder\": \"~/Downloads\", "
        "\"takes\": \"files|pictures|pdf\", \"steps\": [{\"action\": \"…\", \"settings\": {…}}]}. "
        "Steps run one after another. Use only these actions:\n%2").arg(m_asked, acts.join(u'\n'));
    m_described.clear();
    m_askId = AiClient::instance()->ask({{"kind", "typed"}, {"source", "zirah-workflows"}, {"purpose", "chat"},
                                         {"messages", QVariantList{QVariantMap{{"role", "user"}, {"content", prompt}}}}});
    emit describedChanged();
}

void WorkflowsApp::stopDescribing()
{
    if (!m_askId.isEmpty()) AiClient::instance()->stop(m_askId);
    m_askId.clear();
    m_described.clear();
    emit describedChanged();
}

void WorkflowsApp::makeDescribed(const QString &answer)
{
    // The first {…} in the answer; anything else in it is ignored
    const int a = answer.indexOf(u'{'), b = answer.lastIndexOf(u'}');
    const QJsonObject o = a >= 0 && b > a ? QJsonDocument::fromJson(answer.mid(a, b - a + 1).toUtf8()).object() : QJsonObject();
    if (o.isEmpty()) {
        m_described = {{"ok", false}, {"why", tr("The AI’s answer wasn’t a workflow. Try saying it another way.")}};
        emit describedChanged();
        return;
    }
    wf::Flow f = wf::blankFlow(o.value("name").toString().left(80).isEmpty() ? QStringLiteral("New workflow") : o.value("name").toString().left(80), wf::flowIds());
    // Starters that need nothing more than a folder (a shortcut's keys, a
    // time, a network or a web hook are the person's to set, on the sheet)
    static const QStringList okStarters{"drop", "files", "folder", "usb", "phone", "login", "wake", "online", "arrive", "search", "terminal"};
    const QString starter = o.value("starter").toString();
    if (okStarters.contains(starter)) {
        QVariantMap set;
        if (starter == QLatin1String("folder")) set.insert("folder", o.value("folder").toString(QStringLiteral("~/Downloads")).left(200));
        f.starters = {{starter, set}};
    }
    const QString takes = o.value("takes").toString();
    if (takes == QLatin1String("pictures") || takes == QLatin1String("pdf")) f.nodes[0].set.insert("accepts", takes);
    QString prev = f.nodes.first().id;
    double x = 250;
    int skipped = 0;
    for (const QJsonValue &v : o.value("steps").toArray()) {
        const QJsonObject s = v.toObject();
        const QString act = s.value("action").toString();
        const wf::Action *ac = wf::action(act);
        if (!ac || act == QLatin1String("start") || ac->advanced || f.nodes.size() > 12) { ++skipped; continue; }
        // Only the settings the action has, as the kind it has them
        QVariantMap set;
        const QVariantMap given = s.value("settings").toObject().toVariantMap();
        for (const wf::Field &fd : ac->fields)
            if (given.contains(fd.key)) set.insert(fd.key, fd.def.typeId() == QMetaType::Double ? QVariant(given.value(fd.key).toDouble()) : fd.def.typeId() == QMetaType::Bool ? QVariant(given.value(fd.key).toBool()) : QVariant(given.value(fd.key).toString().left(300)));
        const QString id = f.newNodeId();
        f.nodes.append({id, act, QPointF(x, 160), set});
        if (!wf::canConnect(f, {prev, 0, id}).isEmpty()) { f.nodes.removeLast(); ++skipped; continue; }
        f.wires.append({prev, 0, id});
        prev = id;
        x += 210;
    }
    wf::localFolders(f);   // the AI says "~/Downloads"; in Swedish it's ~/Hämtningar
    QVariantList nodes;
    for (const wf::Node &n : f.nodes) {
        const wf::Action *ac = wf::action(n.action);
        QString fx;
        for (const wf::Group &g : wf::groups()) if (ac && g.id == ac->group) fx = g.fx;
        nodes.append(QVariantMap{{"title", wf::boxTitle(f, n)}, {"sub", n.action == QLatin1String("start") ? (f.starters.isEmpty() ? QString() : wf::starterLine(f.starters.first())) : wf::summary(n)},
                                 {"fx", fx}, {"isStart", n.action == QLatin1String("start")}});
    }
    // What to check comes from Zirah's own reading of the boxes, not the AI's word
    QVariantList checks;
    for (const QVariant &r : wf::reachOf(f)) {
        const QVariantMap m = r.toMap();
        checks.append(QVariantMap{{"text", m.value("text").toString() + u'.'}, {"tone", m.value("tone")}});
    }
    checks.append(QVariantMap{{"text", tr("Nothing leaves this computer.")}, {"tone", "ok"}});
    if (skipped) checks.append(QVariantMap{{"text", words::counted(QT_TRANSLATE_N_NOOP("workflows", "%n step(s) the AI gave didn’t fit and were left out."), skipped)}, {"tone", "warn"}});
    if (f.nodes.size() < 2) {
        m_described = {{"ok", false}, {"why", tr("The AI didn’t give steps Zirah can use. Try saying it another way.")}};
    } else {
        m_described = {{"ok", true}, {"asked", m_asked}, {"name", f.name}, {"nodes", nodes}, {"checks", checks},
                       {"flow", QString::fromUtf8(QJsonDocument(f.toJson()).toJson(QJsonDocument::Compact))}};
    }
    emit describedChanged();
}

QString WorkflowsApp::useDescribed()
{
    const QJsonObject o = QJsonDocument::fromJson(m_described.value("flow").toString().toUtf8()).object();
    QString err;
    wf::Flow f = wf::Flow::fromJson(o, &err);
    if (!err.isEmpty() || f.nodes.isEmpty()) return {};
    f.id = wf::makeId(f.name, wf::flowIds());
    if (!wf::saveAllowed(f, &err)) { emit message(err); return {}; }
    Editor::inBackground(this, [f] { return wf::applyStarters(f, true, true); }, [this](const QString &p) { if (!p.isEmpty()) emit message(p); });
    m_described.clear();
    emit describedChanged();
    refresh();
    if (open(f.id)) m_editor.tidy();
    return f.id;
}

// ---- the Runs page ---------------------------------------------------------------------------------
// Every workflow's runs of the last 7 days: the week as stacked bars (the five
// busiest workflows in their colours), then each run with what started it, how
// long it took and how far it got, box by box.

namespace
{
// How each box of a run did, in the workflow's order: ok | bad | part | none
QVariantList stepsOf(const wf::Flow &f, const wf::RunResult &r)
{
    QHash<QString, wf::NodeResult> by;
    for (const wf::NodeResult &n : r.nodes) by.insert(n.id, n);
    QVariantList out;
    for (const wf::Node *n : inOrder(f)) {
        if (out.size() >= 8) break;
        const bool start = n->action == QLatin1String("start");
        if (!by.contains(n->id)) { out.append(QStringLiteral("none")); continue; }
        const wf::NodeResult nr = by.value(n->id);
        if (!nr.error.isEmpty() && nr.out == 0) out.append(QStringLiteral("bad"));
        else if (!nr.error.isEmpty() || nr.failed > 0) out.append(QStringLiteral("part"));
        else if (nr.in > 0 || start) out.append(QStringLiteral("ok"));
        else out.append(QStringLiteral("none"));
    }
    return out;
}
} // namespace

void WorkflowsApp::refreshAllRuns()
{
    const QDate today = QDate::currentDate();
    struct Seen { QString id, name, hue; int n = 0; };
    QHash<QString, Seen> flows;
    QList<QPair<qint64, QVariantMap>> rows;
    QList<QHash<QString, int>> perDay(7);
    QList<int> dayBad(7, 0);
    int total = 0, failed = 0;
    qint64 allMs = 0, slowMs = -1;
    QString slowName;
    for (const QString &id : wf::flowIds()) {
        wf::Flow f;
        if (!wf::loadFlow(id, &f)) continue;
        for (const wf::RunResult &r : wf::runsOf(id, 400)) {
            const QDateTime at = QDateTime::fromMSecsSinceEpoch(r.at);
            const int ago = int(at.date().daysTo(today));
            if (ago < 0 || ago > 6 || r.tried) continue;
            Seen &s = flows[id];
            s.id = id; s.name = f.name; s.hue = f.hue;
            ++s.n;
            ++total;
            ++perDay[6 - ago][id];
            const qint64 ms = qMax<qint64>(0, r.ended - r.at);
            allMs += ms;
            if (ms > slowMs) { slowMs = ms; slowName = f.name; }
            int itemsFailed = 0, inAtFail = 0;
            for (const wf::NodeResult &n : r.nodes) {
                itemsFailed += n.failed;
                if (n.id == r.stoppedAt || (n.failed && !inAtFail)) inAtFail = n.in;
            }
            QString tone = QStringLiteral("ok"), status;
            if (!r.ok) {
                ++failed;
                ++dayBad[6 - ago];
                tone = QStringLiteral("bad");
                status = itemsFailed > 0 && inAtFail > itemsFailed ? tr("%1 of %2").arg(itemsFailed).arg(inAtFail)
                       : tr("Didn’t finish");
            } else if (itemsFailed > 0) {
                // Finished, its red plugs took what didn't work (docs/design.md)
                tone = QStringLiteral("warn");
                status = tr("%n didn’t work", nullptr, itemsFailed);
            } else {
                status = r.files > 1 ? QLocale().toString(r.files) : tr("Done");
            }
            const wf::Node *stop = f.node(r.stoppedAt);
            rows.append({r.at, QVariantMap{{"flow", id}, {"run", r.runId}, {"name", f.name}, {"hue", f.hue}, {"at", r.at},
                                           {"time", ago == 0 ? QLocale().toString(at.time(), QStringLiteral("HH:mm")) : QLocale().dayName(at.date().dayOfWeek(), QLocale::ShortFormat)},
                                           {"by", r.by}, {"byText", words::byText(r.by)}, {"took", words::shortDuration(ms)}, {"ok", r.ok}, {"tone", tone},
                                           {"status", status}, {"why", r.why}, {"stoppedTitle", stop ? wf::boxTitle(f, *stop) : QString()},
                                           {"steps", stepsOf(f, r)}, {"failed", itemsFailed}, {"files", r.files}}});
        }
    }
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QList<Seen> busiest = flows.values();
    std::sort(busiest.begin(), busiest.end(), [](const Seen &a, const Seen &b) { return a.n != b.n ? a.n > b.n : a.name < b.name; });
    busiest = busiest.mid(0, 5);
    // Each in its own colour on the chart: one that shares its colour with a
    // busier one (workflows from one Gallery group do) takes the next free one
    {
        static const QStringList spare{"#0F766E", "#2563EB", "#DB2777", "#7C3AED", "#EA580C", "#0891B2", "#65A30D", "#B45309"};
        QStringList used;
        QHash<QString, QString> chartHue;
        for (Seen &s : busiest) {
            if (s.hue.isEmpty() || used.contains(s.hue, Qt::CaseInsensitive))
                for (const QString &h : spare)
                    if (!used.contains(h, Qt::CaseInsensitive)) { s.hue = h; break; }
            used.append(s.hue);
            chartHue.insert(s.id, s.hue);
        }
        for (auto &r : rows)
            if (const QString h = chartHue.value(r.second.value(QStringLiteral("flow")).toString()); !h.isEmpty()) r.second.insert(QStringLiteral("hue"), h);
    }
    QVariantList legend, days, list;
    for (const Seen &s : std::as_const(busiest)) legend.append(QVariantMap{{"name", s.name}, {"hue", s.hue}, {"n", s.n}});
    for (int i = 0; i < 7; ++i) {
        const QDate d = today.addDays(i - 6);
        QVariantList parts;
        int n = 0, rest = 0;
        for (auto it = perDay.at(i).cbegin(); it != perDay.at(i).cend(); ++it) n += it.value();
        rest = n;
        for (const Seen &s : std::as_const(busiest)) {
            const int k = perDay.at(i).value(s.id);
            if (k) parts.append(QVariantMap{{"hue", s.hue}, {"n", k}});
            rest -= k;
        }
        if (rest > 0) parts.append(QVariantMap{{"hue", "#94A3B8"}, {"n", rest}});
        days.append(QVariantMap{{"day", QLocale().dayName(d.dayOfWeek(), QLocale::ShortFormat)}, {"n", n}, {"bad", dayBad.at(i)}, {"today", i == 6}, {"parts", parts}});
    }
    for (const auto &r : std::as_const(rows)) {
        if (list.size() >= 300) break;
        list.append(r.second);
    }
    m_allRuns = {{"total", total}, {"failed", failed}, {"took", words::duration(allMs)}, {"slowest", slowName}, {"days", days}, {"legend", legend}, {"runs", list}};
    emit allRunsChanged();
}

QVariantMap WorkflowsApp::runDetail(const QString &flowId, const QString &runId) const
{
    wf::Flow f;
    if (!wf::loadFlow(flowId, &f)) return {};
    wf::RunResult run;
    bool found = false;
    for (const wf::RunResult &r : wf::runsOf(flowId, 400))
        if (r.runId == runId) { run = r; found = true; break; }
    if (!found) return {};
    QHash<QString, wf::NodeResult> by;
    for (const wf::NodeResult &n : run.nodes) by.insert(n.id, n);
    QVariantList boxes;
    QString look;
    for (const wf::Node *n : inOrder(f)) {
        const bool start = n->action == QLatin1String("start");
        const bool reached = by.contains(n->id);
        const wf::NodeResult nr = by.value(n->id);
        const wf::Action *a = wf::action(n->action);
        const QString tone = !reached ? QStringLiteral("none") : !nr.error.isEmpty() && nr.out == 0 ? QStringLiteral("bad")
                           : !nr.error.isEmpty() || nr.failed > 0 ? QStringLiteral("part") : (nr.in > 0 || start) ? QStringLiteral("ok") : QStringLiteral("none");
        QString foot;
        if (!reached || (nr.in == 0 && !start && nr.error.isEmpty())) foot = tr("Nothing reached it");
        else if (start) foot = wf::kindWord(wf::kindOut(f, n->id), nr.in);
        else if (!nr.error.isEmpty() && nr.out == 0) foot = nr.error;
        else if (nr.failed > 0) foot = tr("%1 done · %2 didn’t").arg(nr.out).arg(nr.failed);
        else if (n->action == QLatin1String("decide.if")) foot = tr("%1 yes · %2 no").arg(nr.out).arg(nr.no);
        else foot = tr("%1 done").arg(nr.out);
        QString line = start ? (f.starters.isEmpty() ? QString() : wf::starterLine(f.starters.first())) : wf::summary(*n);
        boxes.append(QVariantMap{{"id", n->id}, {"title", start && !f.starters.isEmpty() ? wf::starterTitle(f.starters.first().kind) : wf::boxTitle(f, *n)},
                                 {"sub", line}, {"fx", fxOf(*n)}, {"isStart", start}, {"hazard", a && a->advanced}, {"starter", f.starters.isEmpty() ? QString() : f.starters.first().kind},
                                 {"in", nr.in}, {"out", nr.out}, {"no", nr.no}, {"failed", nr.failed}, {"tries", nr.tries}, {"ms", nr.ms},
                                 {"took", nr.ms > 0 ? words::shortDuration(nr.ms) : QString()}, {"error", nr.error}, {"code", nr.code}, {"tone", tone},
                                 {"foot", foot}, {"items", nr.items}, {"notes", nr.notes}});
        if (look.isEmpty() && (tone == QLatin1String("bad") || tone == QLatin1String("part")) && !nr.items.isEmpty()) look = n->id;
    }
    if (look.isEmpty())
        for (const QVariant &b : std::as_const(boxes)) {
            const QVariantMap m = b.toMap();
            if (!m.value("isStart").toBool() && !m.value("items").toList().isEmpty()) { look = m.value("id").toString(); break; }
        }
    const wf::Node *stop = f.node(run.stoppedAt);
    const bool kept = !run.keep.isEmpty() && QFileInfo(run.keep).isDir();
    // Run again from here: what's done stays done, the rest goes again
    QStringList done, again;
    for (const QVariant &b : std::as_const(boxes)) {
        const QVariantMap m = b.toMap();
        for (const QVariant &it : m.value("items").toList()) {
            const QVariantMap im = it.toMap();
            (im.value("ok").toBool() ? done : again).append(im.value("in").toString());
        }
    }
    return {{"flow", flowId}, {"run", run.runId}, {"name", f.name}, {"hue", f.hue}, {"when", words::when(run.at, true)}, {"ok", run.ok}, {"why", run.why},
            {"kept", kept}, {"stoppedAt", run.stoppedAt}, {"stoppedTitle", stop ? wf::boxTitle(f, *stop) : QString()},
            {"took", words::duration(run.ended - run.at)}, {"by", run.by}, {"byText", words::byText(run.by)}, {"files", run.files},
            {"filesText", words::filesText(run.files)}, {"outputs", run.outputs}, {"boxes", boxes}, {"look", look}, {"texts", run.texts}, {"copied", run.copied}};
}

void WorkflowsApp::runAgain(const QString &flowId, const QString &runId)
{
    if (!wf::isAllowed(flowId)) { emit message(tr("It’s view only until you allow it.")); return; }
    if (!m_demo.isEmpty()) return;
    if (QProcess::startDetached(runnerPath(), {QStringLiteral("--again"), runId, QStringLiteral("--quiet"), flowId}))
        emit message(tr("Running it again from where it stopped…"));
    else
        emit message(tr("The runner didn’t start."));
}

void WorkflowsApp::copyText(const QString &text) const
{
    if (QClipboard *c = QGuiApplication::clipboard()) c->setText(text);
}

QString WorkflowsApp::clipboardText() const
{
    const QClipboard *c = QGuiApplication::clipboard();
    return c ? c->text() : QString();
}

QString WorkflowsApp::importText(const QString &text)
{
    const QByteArray bytes = text.trimmed().toUtf8();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || bytes.size() > 2 * 1024 * 1024) {
        emit message(tr("That isn’t a workflow."));
        return {};
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/pasted");
    QDir().mkpath(dir);
    const QString path = dir + QStringLiteral("/pasted.fxflow");
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) < 0 || !f.commit()) { emit message(tr("It couldn’t be read in.")); return {}; }
    QString err;
    const QString id = wf::importFlow(path, tr("pasted text"), &err);
    QFile::remove(path);
    if (id.isEmpty()) emit message(err);
    refresh();
    return id;
}

// Lockers' Linux boxes, for the questions and settings that name one
void WorkflowsApp::refreshBoxes()
{
    if (!m_demo.isEmpty()) {
        m_boxes = {QVariantMap{{"name", "dev"}, {"system", "Debian 13"}}, QVariantMap{{"name", "web"}, {"system", "Ubuntu 26.04"}}};
        emit boxesChanged();
        return;
    }
    if (m_boxesAsked) return;
    m_boxesAsked = true;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        m_boxesAsked = false;
        if (code != 0) return;
        QVariantList boxes;
        for (const QString &line : QString::fromUtf8(p->readAllStandardOutput()).split(u'\n', Qt::SkipEmptyParts)) {
            const QString name = line.section(u'\t', 0, 0).trimmed();
            if (!name.isEmpty()) boxes.append(QVariantMap{{"name", name}, {"system", line.section(u'\t', 1).trimmed()}});
        }
        m_boxes = boxes;
        emit boxesChanged();
    });
    p->start(QStringLiteral("/usr/bin/podman"), {QStringLiteral("ps"), QStringLiteral("-a"), QStringLiteral("--filter"), QStringLiteral("label=org.zirah.box=1"),
                                                QStringLiteral("--format"), QStringLiteral("{{.Names}}\t{{index .Labels \"org.zirah.box.system\"}}")});
}

// ---- Ask me ------------------------------------------------------------------------------------------
// A running workflow asks through the agent; the agent opens this window with
// the question's id, and only this program may read it and answer (agent.cpp).

void WorkflowsApp::answer(const QVariantMap &a)
{
    const QString id = m_asking.value(QStringLiteral("id")).toString();
    if (!id.isEmpty() && m_demo.isEmpty()) {
        QDBusMessage m = agentCall(QStringLiteral("Answer"));
        m << id << QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(a)).toJson(QJsonDocument::Compact));
        QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
    }
    emit answered();
}
