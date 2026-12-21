#include "workflowsapp.h"

#include "aiclient.h"
#include "catalog.h"
#include "schedule.h"   // src/jobs/core: when a timed workflow runs next
#include "starters.h"
#include "trust.h"
#include "words.h"

#include <QDate>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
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

// A workflow's small picture for its card: boxes at their places, scaled into
// 206 × 52, with straight joins
QVariantMap miniOf(const wf::Flow &f)
{
    if (f.nodes.isEmpty()) return {};
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const wf::Node &n : f.nodes) {
        x0 = qMin(x0, n.pos.x()); y0 = qMin(y0, n.pos.y());
        x1 = qMax(x1, n.pos.x()); y1 = qMax(y1, n.pos.y());
    }
    const double bw = 30, bh = 14, W = 206, H = 52;
    const double sx = x1 > x0 ? (W - bw - 4) / (x1 - x0) : 0, sy = y1 > y0 ? (H - bh - 4) / (y1 - y0) : 0;
    const double s = qMin(sx > 0 ? sx : 1e9, sy > 0 ? sy : 1e9);
    const double scale = s > 1e8 ? 0 : s;
    const double offX = (W - ((x1 - x0) * scale + bw)) / 2, offY = (H - ((y1 - y0) * scale + bh)) / 2;
    QHash<QString, QPointF> at;
    QVariantList boxes, lines;
    for (const wf::Node &n : f.nodes) {
        const QPointF p(offX + (n.pos.x() - x0) * scale, offY + (n.pos.y() - y0) * scale);
        at.insert(n.id, p);
        const wf::Action *a = wf::action(n.action);
        boxes.append(QVariantMap{{"x", p.x()}, {"y", p.y()}, {"w", bw}, {"h", bh}, {"start", n.action == QLatin1String("start")}, {"hazard", a && a->advanced}});
    }
    for (const wf::Wire &w : f.wires) {
        const QPointF a = at.value(w.from), b = at.value(w.to);
        lines.append(QVariantMap{{"x1", a.x() + bw}, {"y1", a.y() + bh / 2}, {"x2", b.x()}, {"y2", b.y() + bh / 2}});
    }
    return {{"boxes", boxes}, {"lines", lines}};
}

wf::Node nodeAt(const QString &id, const QString &action, double x, double y, const QVariantMap &set = {}) { return {id, action, QPointF(x, y), set}; }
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

bool WorkflowsApp::makeSamples()
{
    WorkflowsApp app;
    for (const QString &t : {QStringLiteral("shrink"), QStringLiteral("sort"), QStringLiteral("phone"), QStringLiteral("scans")})
        if (app.fromTemplate(t).isEmpty()) return false;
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
        QString starter = f.starters.isEmpty() ? QStringLiteral("Nothing starts it yet") : wf::starterTitle(f.starters.first().kind);
        QString starterKind = f.starters.isEmpty() ? QString() : f.starters.first().kind;
        if (starterKind == QLatin1String("times")) starter = wf::starterLine(f.starters.first());
        else if (starterKind == QLatin1String("folder")) starter = wf::starterLine(f.starters.first());
        if (!allowed) starter = QStringLiteral("From %1 · not allowed yet").arg(f.origin.from.isEmpty() ? QStringLiteral("someone else") : f.origin.from);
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
                                     {"lastText", runs.isEmpty() ? (allowed ? QStringLiteral("Not run yet") : QStringLiteral("Not run")) : QStringLiteral("Last run ") + words::when(last.at, false)},
                                     {"starter", starter}, {"starterKind", starterKind}, {"starterKinds", kinds}, {"days", days}, {"count", count},
                                     {"countText", count ? QStringLiteral("%1 %2 in 7 days").arg(count).arg(count == 1 ? QStringLiteral("run") : QStringLiteral("runs")) : QStringLiteral("No runs yet")},
                                     {"mini", miniOf(f)}, {"hasCommands", wf::hasCommands(f)}, {"today", today_}, {"changed", f.changed}});
    }
    std::sort(m_library.begin(), m_library.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("changed").toLongLong() > b.toMap().value("changed").toLongLong(); });
    QVariantList bars;
    int total = 0;
    for (int i = 0; i < 7; ++i) {
        const QDate d = today.addDays(i - 6);
        bars.append(QVariantMap{{"day", QLocale::c().dayName(d.dayOfWeek(), QLocale::ShortFormat)}, {"n", perDay.at(i)}, {"today", i == 6}});
        total += perDay.at(i);
    }
    QVariantMap counts;
    for (const QVariant &v : std::as_const(m_library)) {
        const QStringList k = v.toMap().value("starterKinds").toStringList();
        if (k.contains(QStringLiteral("drop"))) counts["drop"] = counts.value("drop").toInt() + 1;
        if (k.contains(QStringLiteral("files"))) counts["files"] = counts.value("files").toInt() + 1;
        if (k.contains(QStringLiteral("folder")) || k.contains(QStringLiteral("usb"))) counts["folders"] = counts.value("folders").toInt() + 1;
        if (k.contains(QStringLiteral("times"))) counts["times"] = counts.value("times").toInt() + 1;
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
        else if (m_filter == QLatin1String("drop")) keep = k.contains(QStringLiteral("drop"));
        else if (m_filter == QLatin1String("files")) keep = k.contains(QStringLiteral("files"));
        else if (m_filter == QLatin1String("folders")) keep = k.contains(QStringLiteral("folder")) || k.contains(QStringLiteral("usb"));
        else if (m_filter == QLatin1String("times")) keep = k.contains(QStringLiteral("times"));
        if (keep) out.append(v);
    }
    return out;
}

void WorkflowsApp::setFilter(const QString &f) { if (f != m_filter) { m_filter = f; emit libraryChanged(); } }
void WorkflowsApp::setView(const QString &v) { if (v != m_view) { m_view = v; if (v == QLatin1String("library")) { m_editor.clearTry(); refresh(); } emit viewChanged(); } }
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

QVariantList WorkflowsApp::templates() const
{
    return {QVariantMap{{"id", "describe"}, {"title", "Describe it"}, {"sub", "The AI draws it"}, {"fx", "ai"}},
            QVariantMap{{"id", "shrink"}, {"title", "Shrink photos"}, {"sub", "For email or chat"}, {"fx", "imageviewer"}},
            QVariantMap{{"id", "sort"}, {"title", "Sort Downloads"}, {"sub", "Into folders by kind"}, {"fx", "downloads"}},
            QVariantMap{{"id", "phone"}, {"title", "Copy phone photos"}, {"sub", "When the phone is plugged in"}, {"fx", "files"}},
            QVariantMap{{"id", "scans"}, {"title", "Pictures into one PDF"}, {"sub", "Right-click in Files"}, {"fx", "pdf"}}};
}

QString WorkflowsApp::fromTemplate(const QString &t)
{
    wf::Flow f;
    if (t == QLatin1String("shrink")) {
        f = wf::blankFlow(QStringLiteral("Shrink photos for email"), wf::flowIds());
        f.hue = QStringLiteral("#DB2777");
        f.nodes[0].set = {{"accepts", "pictures"}};
        f.nodes += {nodeAt("n2", "pictures.resize", 250, 160, {{"width", 1600}}), nodeAt("n3", "decide.if", 460, 160, {{"test", "bigger"}, {"mb", 1}}),
                    nodeAt("n4", "pictures.jpeg", 670, 20, {{"quality", 80}}), nodeAt("n5", "files.save", 880, 160, {{"folder", "~/Pictures/For email"}})};
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n3", 0, "n4"}, {"n3", 1, "n5"}, {"n4", 0, "n5"}};
        f.notes.append({"note1", QPointF(40, 20), 300, QStringLiteral("Work mail only takes pictures under 1 MB, so the bigger ones become JPEGs.")});
    } else if (t == QLatin1String("sort")) {
        f = wf::blankFlow(QStringLiteral("Sort Downloads"), wf::flowIds());
        f.hue = QStringLiteral("#0891B2");
        f.starters = {{"folder", {{"folder", "~/Downloads"}}}};
        f.nodes += {nodeAt("n2", "decide.if", 250, 160, {{"test", "picture"}}), nodeAt("n3", "files.move", 460, 20, {{"folder", "~/Pictures"}}),
                    nodeAt("n4", "decide.if", 460, 300, {{"test", "pdf"}}), nodeAt("n5", "files.move", 670, 300, {{"folder", "~/Documents"}})};
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}, {"n2", 1, "n4"}, {"n4", 0, "n5"}};
    } else if (t == QLatin1String("phone")) {
        f = wf::blankFlow(QStringLiteral("Copy phone photos"), wf::flowIds());
        f.hue = QStringLiteral("#2563EB");
        f.starters = {{"usb", {{"label", ""}, {"folder", "DCIM"}}}};
        f.nodes[0].set = {{"accepts", "pictures"}};
        f.nodes += {nodeAt("n2", "files.copy", 250, 160, {{"folder", "~/Pictures/Imports"}}), nodeAt("n3", "tell.notify", 460, 160, {{"text", "{count} copied"}})};
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}};
    } else if (t == QLatin1String("scans")) {
        f = wf::blankFlow(QStringLiteral("Pictures into one PDF"), wf::flowIds());
        f.hue = QStringLiteral("#7C3AED");
        f.starters = {{"files", {}}};
        f.nodes[0].set = {{"accepts", "pictures"}};
        f.nodes += {nodeAt("n2", "pdf.make", 250, 160, {{"page", "a4"}, {"pattern", "Scans {date}"}}), nodeAt("n3", "files.save", 460, 160, {{"folder", "~/Documents"}})};
        f.wires = {{"n1", 0, "n2"}, {"n2", 0, "n3"}};
    } else {
        return {};
    }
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
        "Reply with JSON only, like {\"name\": \"…\", \"starter\": \"drop|files|folder|usb|login\", \"folder\": \"~/Downloads\", "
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
    static const QStringList okStarters{"drop", "files", "folder", "usb", "login"};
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
    if (skipped) checks.append(QVariantMap{{"text", tr("%n step(s) the AI gave didn’t fit and were left out.", nullptr, skipped)}, {"tone", "warn"}});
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
