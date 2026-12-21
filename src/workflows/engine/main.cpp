// zirah-workflow-run: runs one workflow (or tries it with a file).
//
//   zirah-workflow-run [--by STARTER] ID [FILE…]        run it on these files
//   zirah-workflow-run --again RUN ID                   carry on a run that stopped
//   zirah-workflow-run --try --work DIR ID FILE         try it: nothing outside DIR
//                                                       changes; the result as JSON
//   zirah-workflow-run --json …                         print the result as JSON
//   zirah-workflow-run --quiet …                        no notifications
//
// A starter that brings no files (set times, logging in, Wi-Fi, a shortcut)
// runs it with none: the start box's "Files to use" says which. Zirah Jobs
// runs it for "At set times"; the desktop, Files and the agent for the rest.
// It refuses a workflow that isn't allowed (trust.h).
#include "catalog.h"
#include "flow.h"
#include "run.h"
#include "trust.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <atomic>
#include <cstdio>
#include <csignal>

namespace
{
std::atomic<bool> g_stop{false};
void onSignal(int) { g_stop = true; }

void say(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stderr); }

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
    bool tryOnly = false, json = false, quiet = false;
    QString by = QStringLiteral("you"), again, work;
    while (!args.isEmpty() && args.first().startsWith(QLatin1String("--"))) {
        const QString a = args.takeFirst();
        if (a == QLatin1String("--try")) tryOnly = true;
        else if (a == QLatin1String("--json")) json = true;
        else if (a == QLatin1String("--quiet")) quiet = true;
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
    if (files.isEmpty() && again.isEmpty() && !wf::starterBringsFiles(by)) files = wf::filesToUse(flow);

    if (!tryOnly) wf::cleanWorkRoot();
    // One run of a workflow at a time from a timer or the agent: a second waits
    QLockFile lock(wf::workRoot() + u'/' + id + QStringLiteral(".lock"));
    if (!tryOnly) {
        QDir().mkpath(wf::workRoot());
        lock.setStaleLockTime(0);
        if (!lock.tryLock(10 * 60 * 1000)) { say(QStringLiteral("zirah-workflow-run: another run of it is still going")); return 75; }
    }

    wf::RunOptions o;
    o.tryOnly = tryOnly;
    o.by = by;
    o.again = again;
    o.workDir = work;
    o.cancelled = [] { return g_stop.load(); };
    o.progress = [&](const QString &node, int done, int total) {
        if (json || node.isEmpty()) return;
        // The box as the diagram names it ("2/3 Resize"), for the journal and Zirah Jobs' log
        const wf::Node *n = flow.node(node);
        say(QStringLiteral("%1/%2 %3").arg(done + 1).arg(total).arg(n ? wf::boxTitle(flow, *n) : node));
    };
    const wf::RunResult r = wf::runFlow(flow, files, o);
    // One kind for the words ("3 pictures"), or "files" when they're mixed
    QString kind = files.isEmpty() ? QStringLiteral("files") : wf::kindOfFile(files.first());
    for (const QString &f : std::as_const(files))
        if (wf::kindOfFile(f) != kind) { kind = QStringLiteral("files"); break; }

    if (json) std::fputs(QJsonDocument(r.toJson()).toJson(QJsonDocument::Compact).append('\n').constData(), stdout);
    else if (r.ok) say(QStringLiteral("%1: done, %2").arg(flow.name, wf::kindWord(kind, r.files)));
    else say(QStringLiteral("%1: didn’t finish: %2").arg(flow.name, r.why));

    if (!quiet && !tryOnly) {
        if (!r.ok) {
            const wf::Node *stop = flow.node(r.stoppedAt);
            const QString box = stop ? wf::boxTitle(flow, *stop) : QString();
            QString body = r.why.endsWith(u'.') ? r.why : r.why + u'.';
            if (!r.keep.isEmpty()) body += QStringLiteral(" The files done so far are kept for 7 days.");
            notify(QStringLiteral("%1 didn’t finish").arg(flow.name), box.isEmpty() ? body : box + QStringLiteral(": ") + body, flow.id, true);
        } else if (r.ok && r.files > 0 && wf::starterBringsFiles(by) && !hasNotifyBox(flow)) {
            QString where;
            if (!r.outputs.isEmpty()) where = QStringLiteral(", now in ") + shortPath(QFileInfo(r.outputs.first()).absolutePath());
            notify(QStringLiteral("%1 is done").arg(flow.name), wf::kindWord(kind, r.files) + where + u'.', flow.id, false);
        }
    }
    return r.ok ? 0 : (r.nodes.value(0).code == QLatin1String("refused") ? 77 : 1);
}
