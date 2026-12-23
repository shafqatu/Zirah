// zirah-workflow-run: runs one workflow (or tries it with a file).
//
//   zirah-workflow-run [--by STARTER] ID [FILE…]        run it on these files
//   zirah-workflow-run --again RUN ID                   carry on a run that stopped
//   zirah-workflow-run --try --work DIR ID FILE         try it: nothing outside DIR
//                                                       changes; the result as JSON
//   zirah-workflow-run --json …                         print the result as JSON
//   zirah-workflow-run --quiet …                        no notifications
//   zirah-workflow-run --text-stdin …                   what comes on its input is the text that goes in
//   zirah-workflow-run --text TEXT …                    or this text (a web hook's body, from the agent)
//   zirah-workflow-run --print …                        the text that reaches an end, on its output
//   zirah-workflow-run --detail KEY=VALUE …             a detail every item starts with (the agent:
//                                                       which network, which drive)
//
// A starter that brings no files (set times, logging in, Wi-Fi, a shortcut)
// runs it with none: the start box's "Files to use" says which. Zirah Jobs
// runs it for "At set times"; the desktop, Files, the agent and the terminal
// command (zirah-workflow) for the rest. It refuses a workflow that isn't
// allowed (trust.h).
//
// One run of a workflow at a time, as its settings say: "one" leaves a second
// start out (exit 75), "queue" makes it wait its turn, "restart" stops the
// run that's going and starts again. Exit codes: 0 done, 1 didn't finish,
// 64 wrong use, 66 no such workflow, 75 busy, 77 not allowed.
#include "catalog.h"
#include "flow.h"
#include "run.h"
#include "session.h"
#include "trust.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QThread>
#include <atomic>
#include <cstdio>
#include <csignal>
#include <unistd.h>

namespace
{
std::atomic<bool> g_stop{false};
void onSignal(int) { g_stop = true; }

void say(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stderr); }
QString tr(const char *s, const char *meaning = nullptr) { return QCoreApplication::translate("workflows", s, meaning); }

QString shortPath(const QString &p) { return wf::placeWords(p); }

void notify(const QString &title, const QString &body, const QString &flowId, bool urgent)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                    QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QVariantMap hints{{"desktop-entry", QStringLiteral("org.zirah.Workflows")}, {"urgency", QVariant::fromValue(uchar(urgent ? 2 : 1))},
                      {"x-zirah-open", QStringLiteral("zirah-workflows --open ") + flowId}};
    m << QStringLiteral("Zirah Workflows") << uint(0) << QStringLiteral("zirah-workflows") << title << body << QStringList() << hints << int(urgent ? 0 : 8000);
    QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
}

// The agent's list of what's running (the top bar's light, Stop); it may not be there
void tellAgent(const QJsonObject &o)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.WorkflowsAgent"), QStringLiteral("/org/zirah/WorkflowsAgent"),
                                                    QStringLiteral("org.zirah.WorkflowsAgent1"), QStringLiteral("Progress"));
    m << QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
}

QByteArray readAllStdin(qint64 most)
{
    QByteArray in;
    char buf[65536];
    for (;;) {
        const ssize_t n = ::read(0, buf, sizeof buf);
        if (n <= 0) break;
        in.append(buf, n);
        if (in.size() > most) { in.truncate(most); break; }
    }
    return in;
}

bool hasNotifyBox(const wf::Flow &f)
{
    for (const wf::Node &n : f.nodes)
        if (n.action == QLatin1String("tell.notify")) return true;
    return false;
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-workflow-run"));
    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    QStringList args = app.arguments().mid(1);
    // --list STARTER [FILE…]: the allowed workflows with that starter that take
    // (at least one of) these files, for Files' right-click menu and the desktop
    if (args.value(0) == QLatin1String("--list")) {
        const QString starter = args.value(1);
        QStringList kinds;
        for (const QString &f : args.mid(2)) kinds.append(wf::kindOfFile(f));
        QJsonArray out;
        for (const QString &fid : wf::flowIds()) {
            wf::Flow f;
            if (!wf::loadFlow(fid, &f) || !f.hasStarter(starter) || !wf::isAllowed(fid)) continue;
            const QString takes = wf::kindOut(f, f.start()->id);
            int fits = 0;
            for (const QString &k : kinds) fits += wf::kindFits(k, takes) ? 1 : 0;
            if (!kinds.isEmpty() && !fits) continue;
            out.append(QJsonObject{{"id", f.id}, {"name", f.name}, {"hue", f.hue}, {"takes", takes}, {"fits", fits}});
        }
        std::fputs(QJsonDocument(out).toJson(QJsonDocument::Compact).append('\n').constData(), stdout);
        return 0;
    }
    bool tryOnly = false, json = false, quiet = false, textStdin = false, print = false;
    QString by = QStringLiteral("you"), again, work;
    QStringList texts;
    QVariantMap details;
    while (!args.isEmpty() && args.first().startsWith(QLatin1String("--"))) {
        const QString a = args.takeFirst();
        if (a == QLatin1String("--try")) tryOnly = true;
        else if (a == QLatin1String("--json")) json = true;
        else if (a == QLatin1String("--quiet")) quiet = true;
        else if (a == QLatin1String("--text-stdin")) textStdin = true;
        else if (a == QLatin1String("--print")) print = true;
        else if (a == QLatin1String("--text") && !args.isEmpty()) texts.append(args.takeFirst());
        else if (a == QLatin1String("--detail") && !args.isEmpty()) {
            const QString kv = args.takeFirst();
            const QString key = kv.section(u'=', 0, 0);
            static const QRegularExpression ok(QStringLiteral("^[A-Za-z][A-Za-z0-9_]{0,31}$"));
            if (ok.match(key).hasMatch()) details.insert(key, kv.section(u'=', 1).left(4096));
        }
        else if (a == QLatin1String("--by") && !args.isEmpty()) by = args.takeFirst();
        else if (a == QLatin1String("--again") && !args.isEmpty()) again = args.takeFirst();
        else if (a == QLatin1String("--work") && !args.isEmpty()) work = args.takeFirst();
        else if (a == QLatin1String("--")) break;
        else { say(QStringLiteral("zirah-workflow-run: unknown option ") + a); return 64; }
    }
    if (args.isEmpty()) { say(QStringLiteral("usage: zirah-workflow-run [--by STARTER] ID [FILE…]")); return 64; }
    const QString id = args.takeFirst();
    wf::Flow flow;
    QString error;
    if (!wf::loadFlow(id, &flow, &error)) { say(QStringLiteral("zirah-workflow-run: ") + error); return 66; }
    if (tryOnly && work.isEmpty()) { say(QStringLiteral("zirah-workflow-run: --try needs --work DIR")); return 64; }
    if (tryOnly) {
        // The try's folder must be one of ours, made for it
        const QString root = QFileInfo(wf::workRoot()).absoluteFilePath() + u'/';
        if (!QFileInfo(work).absoluteFilePath().startsWith(root)) { say(QStringLiteral("zirah-workflow-run: --work must be under ") + root); return 64; }
    }

    QStringList files;
    for (const QString &a : args) files.append(QFileInfo(a).absoluteFilePath());
    if (files.isEmpty() && again.isEmpty() && !textStdin && texts.isEmpty() && !wf::starterBringsFiles(by)) files = wf::filesToUse(flow);

    // Text: piped in (the terminal), or given (a web hook, through the agent)
    QList<wf::Item> textItems;
    if (textStdin) {
        const QByteArray in = readAllStdin(qint64(64) << 20);
        textItems.append(wf::Item::ofText(QString::fromUtf8(in), QCoreApplication::translate("workflows", "Text")));
    }
    for (const QString &t : std::as_const(texts)) textItems.append(wf::Item::ofText(t, QCoreApplication::translate("workflows", "Text")));

    if (!tryOnly) wf::cleanWorkRoot();
    // One run of a workflow at a time, as it's set: one | queue | restart
    QLockFile lock(wf::workRoot() + u'/' + id + QStringLiteral(".lock"));
    if (!tryOnly) {
        QDir().mkpath(wf::workRoot());
        lock.setStaleLockTime(0);
        const QString mode = flow.mode();
        if (mode == QLatin1String("one")) {
            if (!lock.tryLock(0)) { say(QStringLiteral("zirah-workflow-run: %1 is running already; this start is left out").arg(flow.name)); return 75; }
        } else if (mode == QLatin1String("restart")) {
            if (!lock.tryLock(0)) {
                qint64 pid = 0;
                QString host, appName;
                // Only a runner of ours: the lock's process must be this program
                if (lock.getLockInfo(&pid, &host, &appName) && pid > 1 && appName == app.applicationName() &&
                    QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).canonicalFilePath() == QFileInfo(QStringLiteral("/proc/self/exe")).canonicalFilePath())
                    ::kill(pid_t(pid), SIGTERM);
                if (!lock.tryLock(30 * 1000)) { say(tr("zirah-workflow-run: the run that’s going didn’t stop")); return 75; }
            }
        } else if (!lock.tryLock(10 * 60 * 1000)) {
            say(QStringLiteral("zirah-workflow-run: another run of it is still going"));
            return 75;
        }
    }

    wf::RunOptions o;
    o.tryOnly = tryOnly;
    o.by = by;
    o.again = again;
    o.workDir = work;
    o.texts = textItems;
    o.details = details;
    o.cancelled = [] { return g_stop.load(); };
    wf::RunnerSession session(o.cancelled);
    o.session = &session;
    // (Nothing is taken from the clipboard here: only a workflow with a Take
    // the clipboard box reads it, and the shell checks that, src/shell/workflowbridge.cpp)
    const bool tellIt = !tryOnly && !json;
    QJsonObject now{{"flow", flow.id}, {"name", flow.name}, {"hue", flow.hue}, {"by", by}, {"pid", qint64(::getpid())}, {"state", "running"}};
    if (tellIt) tellAgent(now);
    o.progress = [&](const QString &node, int done, int total) {
        const wf::Node *n = flow.node(node);
        if (tellIt) {
            now.insert("box", n ? wf::boxTitle(flow, *n) : QString());
            now.insert("step", done);
            now.insert("steps", total);
            now.insert("item", 0);
            now.insert("items", 0);
            tellAgent(now);
        }
        if (json || node.isEmpty() || print) return;
        // The box as the diagram names it ("2/3 Resize"), for the journal and Zirah Jobs' log
        say(QStringLiteral("%1/%2 %3").arg(done + 1).arg(total).arg(n ? wf::boxTitle(flow, *n) : node));
    };
    // A long box (Resize on 400 photos) says how far it is, a few times a second at most
    QElapsedTimer lastTold;
    lastTold.start();
    o.itemProgress = [&](const QString &, int item, int items) {
        if (!tellIt || lastTold.elapsed() < 300) return;
        lastTold.restart();
        now.insert("item", item);
        now.insert("items", items);
        tellAgent(now);
    };
    if (print) {
        o.ended = [](const wf::Item &i) {
            if (!i.hasText) return;
            QByteArray t = i.text.toUtf8();
            if (!t.endsWith('\n')) t.append('\n');
            std::fwrite(t.constData(), 1, size_t(t.size()), stdout);
            std::fflush(stdout);
        };
    }
    const wf::RunResult r = wf::runFlow(flow, files, o);
    if (tellIt) {
        now.insert("state", r.ok ? "done" : "failed");
        now.insert("run", r.runId);
        now.insert("why", r.why);
        tellAgent(now);
    }
    // One kind for the words ("3 pictures"), or "files" when they're mixed
    QString kind = files.isEmpty() ? QStringLiteral("files") : wf::kindOfFile(files.first());
    for (const QString &f : std::as_const(files))
        if (wf::kindOfFile(f) != kind) { kind = QStringLiteral("files"); break; }

    if (json) std::fputs(QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact).append('\n').constData(), stdout);
    else if (print) { if (!r.ok) say(tr("%1: didn’t finish: %2").arg(flow.name, r.why)); }
    else if (r.ok) say(tr("%1: done, %2").arg(flow.name, wf::kindWord(kind, r.files)));
    else say(tr("%1: didn’t finish: %2").arg(flow.name, r.why));

    if (!quiet && !tryOnly && by != QLatin1String("terminal")) {
        // Stopped (the top bar's Stop, the app's): the top bar shows it, and
        // Runs keeps it; no notification for what you just did yourself
        if (!r.ok && !g_stop.load()) {
            const wf::Node *stop = flow.node(r.stoppedAt);
            // One refused before it started names no box: the start box is
            // called after its starter ("From Search"), which didn't start it
            const QString box = stop && stop->action != QLatin1String("start") ? wf::boxTitle(flow, *stop) : QString();
            QString body = r.why.endsWith(u'.') ? r.why : r.why + u'.';
            if (!r.keep.isEmpty()) body += u' ' + tr("The files done so far are kept for 7 days.");
            notify(tr("%1 didn’t finish").arg(flow.name), box.isEmpty() ? body : tr("%1: %2", "box: why it stopped").arg(box, body), flow.id, true);
        } else if (r.ok && r.files > 0 && wf::starterBringsFiles(by) && !hasNotifyBox(flow)) {
            notify(tr("%1 is done").arg(flow.name),
                   r.outputs.isEmpty() ? tr("%1.", "3 pictures.").arg(wf::kindWord(kind, r.files))
                                       : tr("%1, now in %2.").arg(wf::kindWord(kind, r.files), shortPath(QFileInfo(r.outputs.first()).absolutePath())),
                   flow.id, false);
        }
    }
    return r.ok ? 0 : (r.nodes.value(0).code == QLatin1String("refused") ? 77 : 1);
}
