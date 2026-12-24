// zirah-workflow: Zirah Workflows from the terminal (0.9.7).
//
//   zirah-workflow list                  your workflows: which may run, what starts them
//   zirah-workflow run NAME [FILE…]      runs it; what's piped in is the text that goes in,
//                                        and the text that reaches an end comes out:
//                                          git diff | zirah-workflow run "Tidy diff" > tidy.txt
//   zirah-workflow try NAME [FILE…]      what it would do, changing nothing
//   zirah-workflow runs [NAME]           its last runs (or everyone's)
//
// NAME is a workflow's name or id, or the start of one. Only workflows you've
// allowed in Zirah Workflows run: this command can't allow one. Exit codes as
// the runner's: 0 done, 1 didn't finish, 64 wrong use, 66 no such workflow,
// 75 busy (one at a time), 77 not allowed.
#include "catalog.h"
#include "flow.h"
#include "run.h"
#include "trust.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <vector>

namespace
{
QString tr(const char *s) { return QCoreApplication::translate("workflows", s); }
void out(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stdout); }
void err(const QString &s) { std::fputs((s + u'\n').toUtf8().constData(), stderr); }

QString runner()
{
    const QByteArray env = qgetenv("ZIRAH_WORKFLOW_RUN");
    return env.isEmpty() ? QStringLiteral("/usr/libexec/zirah-workflow-run") : QString::fromLocal8Bit(env);
}

bool colour() { return ::isatty(1) && qEnvironmentVariableIsEmpty("NO_COLOR"); }
QString bold(const QString &s) { return colour() ? QStringLiteral("\x1b[1m") + s + QStringLiteral("\x1b[0m") : s; }
QString dim(const QString &s) { return colour() ? QStringLiteral("\x1b[2m") + s + QStringLiteral("\x1b[0m") : s; }
QString red(const QString &s) { return colour() ? QStringLiteral("\x1b[31m") + s + QStringLiteral("\x1b[0m") : s; }
QString green(const QString &s) { return colour() ? QStringLiteral("\x1b[32m") + s + QStringLiteral("\x1b[0m") : s; }
QString yellow(const QString &s) { return colour() ? QStringLiteral("\x1b[33m") + s + QStringLiteral("\x1b[0m") : s; }

int usage(bool wrong)
{
    const QString text = tr("Usage:\n"
                            "  zirah-workflow list                  your workflows\n"
                            "  zirah-workflow run NAME [FILE…]      run one (what’s piped in goes in, the text at its end comes out)\n"
                            "  zirah-workflow try NAME [FILE…]      what it would do, changing nothing\n"
                            "  zirah-workflow runs [NAME]           the last runs\n"
                            "NAME is a workflow’s name or id, or its start. Allow workflows in Zirah Workflows.");
    (wrong ? err : out)(text);
    return wrong ? 64 : 0;
}

QList<wf::Flow> allFlows()
{
    QList<wf::Flow> list;
    for (const QString &id : wf::flowIds()) {
        wf::Flow f;
        if (wf::loadFlow(id, &f)) list.append(f);
    }
    std::sort(list.begin(), list.end(), [](const wf::Flow &a, const wf::Flow &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return list;
}

// By id, then name, then the start of either; "" and why when it can't be told
QString find(const QString &name, QString *why)
{
    const QList<wf::Flow> list = allFlows();
    for (const wf::Flow &f : list)
        if (f.id == name) return f.id;
    for (const wf::Flow &f : list)
        if (f.name.compare(name, Qt::CaseInsensitive) == 0) return f.id;
    QStringList close;
    QString one;
    for (const wf::Flow &f : list)
        if (f.id.startsWith(name, Qt::CaseInsensitive) || f.name.startsWith(name, Qt::CaseInsensitive)) {
            close.append(QStringLiteral("  %1 (%2)").arg(f.name, f.id));
            one = f.id;
        }
    if (close.size() == 1) return one;
    *why = close.isEmpty() ? tr("No workflow is called “%1”. zirah-workflow list shows them.").arg(name)
                           : tr("“%1” could be:\n%2").arg(name, close.join(u'\n'));
    return {};
}

QString starters(const wf::Flow &f)
{
    QStringList s;
    for (const wf::Starter &st : f.starters) s.append(wf::starterTitle(st.kind));
    return s.isEmpty() ? tr("nothing starts it") : s.join(QStringLiteral(", "));
}

QString when(qint64 ms)
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms);
    const QDate d = t.date();
    const QString time = QLocale().toString(t.time(), QLocale::ShortFormat);
    if (d == QDate::currentDate()) return tr("today %1").arg(time);
    if (d == QDate::currentDate().addDays(-1)) return tr("yesterday %1").arg(time);
    return QLocale().toString(d, QLocale::ShortFormat) + u' ' + time;
}

int list(bool namesOnly)
{
    const QList<wf::Flow> flows = allFlows();
    if (namesOnly) {   // for the shell's completion: id:name
        for (const wf::Flow &f : flows)
            if (wf::isAllowed(f.id)) out(f.id + u':' + QString(f.name).replace(u':', QStringLiteral("\\:")));
        return 0;
    }
    if (flows.isEmpty()) { out(tr("No workflows yet. Make one in Zirah Workflows, or add one from its gallery.")); return 0; }
    for (const wf::Flow &f : flows) {
        const bool allowed = wf::isAllowed(f.id);
        const QList<wf::RunResult> runs = wf::runsOf(f.id);
        QString last;
        if (!runs.isEmpty()) last = runs.first().ok ? green(tr("done %1").arg(when(runs.first().at))) : red(tr("didn’t finish %1").arg(when(runs.first().at)));
        const QString takes = f.start() ? wf::kindOut(f, f.start()->id) : QString();
        out(QStringLiteral("%1  %2").arg(bold(f.name), dim(f.id)));
        out(QStringLiteral("    %1%2%3").arg(starters(f), takes == QLatin1String("text") ? tr(" · takes text") : QString(),
                                              allowed ? QString() : red(tr(" · not allowed yet: open it in Zirah Workflows"))));
        if (!last.isEmpty()) out(QStringLiteral("    ") + last);
    }
    return 0;
}

int runs(const QString &name)
{
    QStringList ids;
    if (!name.isEmpty()) {
        QString why;
        const QString id = find(name, &why);
        if (id.isEmpty()) { err(why); return 66; }
        ids = {id};
    } else {
        ids = wf::flowIds();
    }
    QList<wf::RunResult> all;
    for (const QString &id : ids) all += wf::runsOf(id).mid(0, 20);
    std::sort(all.begin(), all.end(), [](const wf::RunResult &a, const wf::RunResult &b) { return a.at > b.at; });
    if (all.isEmpty()) { out(tr("No runs yet.")); return 0; }
    for (const wf::RunResult &r : all.mid(0, 20)) {
        // A run whose red plugs took what didn't work still finished (docs/design.md)
        int failed = 0;
        for (const wf::NodeResult &n : r.nodes) failed += n.failed;
        const QString state = r.tried ? dim(tr("tried"))
            : r.ok ? (failed > 0 ? yellow(QCoreApplication::translate("workflows", "done, %n didn’t work", nullptr, failed)) : green(tr("done")))
                   : red(tr("didn’t finish"));
        out(QStringLiteral("%1  %2  %3  %4").arg(dim(when(r.at)), bold(r.name.isEmpty() ? r.flowId : r.name), state, dim(tr("by %1").arg(r.by))));
        if (!r.ok && !r.why.isEmpty()) out(QStringLiteral("    ") + r.why);
        for (const QString &o : r.outputs.mid(0, 3)) out(QStringLiteral("    → ") + o);
        if (r.outputs.size() > 3) out(QStringLiteral("    ") + dim(tr("and %1 more").arg(r.outputs.size() - 3)));
    }
    return 0;
}

int tryIt(const QString &id, const QStringList &files)
{
    QDir().mkpath(wf::workRoot());
    QTemporaryDir work(wf::workRoot() + QStringLiteral("/try-cli-XXXXXX"));
    if (!work.isValid()) { err(tr("No room to try it")); return 1; }
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    QStringList args{QStringLiteral("--try"), QStringLiteral("--work"), work.path(), QStringLiteral("--json"), QStringLiteral("--by"), QStringLiteral("terminal"),
                     QStringLiteral("--"), id};
    for (const QString &f : files) args.append(QFileInfo(f).absoluteFilePath());
    p.start(runner(), args);
    if (!p.waitForFinished(30 * 60 * 1000)) { err(tr("The try didn’t finish")); return 1; }
    const QJsonObject r = QJsonDocument::fromJson(p.readAllStandardOutput()).object();
    if (r.isEmpty()) return p.exitCode();
    wf::Flow f;
    wf::loadFlow(id, &f);
    for (const QJsonValue &v : r.value("nodes").toArray()) {
        const QJsonObject n = v.toObject();
        const wf::Node *node = f.node(n.value("id").toString());
        if (!node) continue;
        const int in = n.value("in").toInt(), outN = n.value("out").toInt();
        QString line = QStringLiteral("%1  %2 → %3").arg(bold(wf::boxTitle(f, *node))).arg(in).arg(outN);
        if (!n.value("error").toString().isEmpty()) line += u' ' + red(n.value("error").toString());
        out(line);
    }
    for (const QJsonValue &v : r.value("notes").toArray()) out(dim(QStringLiteral("  · ") + v.toString()));
    for (const QJsonValue &v : r.value("texts").toArray()) out(v.toString());
    out(r.value("ok").toBool() ? green(tr("It would finish. Nothing was changed.")) : red(tr("It wouldn’t finish: %1").arg(r.value("why").toString())));
    return r.value("ok").toBool() ? 0 : 1;
}

// Hands over to the runner, which prints the text at the end and exits as it went
int run(const QString &id, const QStringList &files)
{
    std::vector<std::string> args{runner().toStdString(), "--by", "terminal", "--print"};
    if (!::isatty(0)) args.emplace_back("--text-stdin");
    args.emplace_back("--");
    args.emplace_back(id.toStdString());
    for (const QString &f : files) args.emplace_back(QFile::encodeName(QFileInfo(f).absoluteFilePath()).toStdString());
    std::vector<char *> argv;
    for (auto &a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    std::fflush(stdout);
    ::execv(argv.front(), argv.data());
    err(tr("The runner didn’t start: %1").arg(QString::fromLocal8Bit(std::strerror(errno))));
    return 1;
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-workflow"));
    QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) return usage(true);
    const QString what = args.takeFirst();
    if (what == QLatin1String("help") || what == QLatin1String("--help") || what == QLatin1String("-h")) return usage(false);
    if (what == QLatin1String("list")) return list(args.value(0) == QLatin1String("--names"));
    if (what == QLatin1String("runs")) return runs(args.value(0));
    if (what == QLatin1String("run") || what == QLatin1String("try")) {
        if (args.isEmpty()) return usage(true);
        QString why;
        const QString id = find(args.takeFirst(), &why);
        if (id.isEmpty()) { err(why); return 66; }
        if (!wf::isAllowed(id)) {
            err(tr("It isn’t allowed to run yet. Open it in Zirah Workflows and allow it there: zirah-workflows --open %1").arg(id));
            return 77;
        }
        if (!args.isEmpty() && args.first() == QLatin1String("--")) args.removeFirst();
        return what == QLatin1String("run") ? run(id, args) : tryIt(id, args);
    }
    err(tr("zirah-workflow doesn’t know “%1”.").arg(what));
    return usage(true);
}
