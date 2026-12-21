// crontab: Zirah's own, for people who type it. There is no cron on Zirah:
// this shows and changes your Zirah jobs (systemd timers, the same jobs as in
// Zirah Jobs) written as cron lines.
//
//   crontab -l          your jobs as a crontab
//   crontab -e          edit them in $VISUAL, $EDITOR or nano
//   crontab -r [-i]     delete all your jobs (asks first on a terminal)
//   crontab FILE | -    make your jobs what the file says
//
// Each job's "# job: ID" line keeps it the same job; a line without one
// becomes a new job; a job whose lines are gone is deleted.
#include "control.h"
#include "job.h"
#include "schedule.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QSet>
#include <QFile>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QTextStream>

#include <cstdio>
#include <unistd.h>

using namespace jobs;

namespace
{
QTextStream out(stdout), err(stderr);

QString tr(const char *s, const char *c = nullptr, int n = -1) { return QCoreApplication::translate("crontab", s, c, n); }

// Without a terminal to ask on, the answer is whenNoTerminal: yes for
// "Delete the job?" (cron replaces a crontab without asking), no for
// "Edit again?" (a scripted editor would otherwise go round for ever).
bool askYes(const QString &question, bool whenNoTerminal = true)
{
    if (!isatty(0)) return whenNoTerminal;
    out << question << " (y/n) " << Qt::flush;
    QTextStream in(stdin);
    const QString a = in.readLine().trimmed().toLower();
    return a == QLatin1String("y") || a == QLatin1String("yes");
}

QString attrs(const Job &j)
{
    QStringList a;
    if (j.where == QLatin1String("box")) a << QStringLiteral("in box ") + j.target;
    if (j.where == QLatin1String("container")) a << QStringLiteral("in container ") + j.target;
    if (j.paused) a << QStringLiteral("paused");
    return a.isEmpty() ? QString() : QStringLiteral("  [") + a.join(QStringLiteral(", ")) + QLatin1Char(']');
}

QString crontabText()
{
    QString t;
    t += QStringLiteral("# Your Zirah jobs, written as cron lines. There is no cron on Zirah: these are\n"
                        "# systemd timers, the same jobs as in Zirah Jobs. Change them here or there.\n"
                        "# A job's \"# job:\" line keeps it the same job, a line without one becomes a new\n"
                        "# job, and deleting a job's lines deletes it.\n"
                        "#\n"
                        "# minute hour day month weekday  command\n");
    for (const Job &j : loadJobs(false)) {
        const QString cron = toCron(j.schedule);
        t += QStringLiteral("\n# job: %1  %2%3\n").arg(j.id, j.name, attrs(j));
        if (cron.isEmpty()) {
            t += QStringLiteral("#   (%1: not something cron can say; change it in Zirah Jobs)\n")
                     .arg(j.schedule.kind == Schedule::Login ? tr("runs when you log in") : tr("systemd: ") + toCalendar(j.schedule).join(QStringLiteral("; ")));
            continue;
        }
        t += (j.paused ? QStringLiteral("#") : QString()) + cron + QLatin1Char(' ') + j.command + QLatin1Char('\n');
    }
    return t;
}

struct Entry
{
    int line = 0;
    QString id;        // from its "# job:" line
    QString name;
    QString where = QStringLiteral("zirah"), target;
    bool paused = false;
    bool keep = false; // a job cron can't say: left as it is
    QString cronText, command;
    Schedule schedule;
};

// Reads a crontab; false with the reasons when a line can't be read
bool parse(const QString &text, QList<Entry> *entries, QStringList *problems, QStringList *notes)
{
    static const QRegularExpression marker(QStringLiteral("^#\\s*job:\\s*([a-z0-9-]+)\\s*(.*?)\\s*(?:\\[(.*)\\])?\\s*$"));
    static const QRegularExpression env(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*\\s*="));
    const QStringList lines = text.split(QLatin1Char('\n'));
    Entry pending;
    bool havePending = false;
    auto flushKeep = [&]() {
        if (havePending) { pending.keep = true; entries->append(pending); havePending = false; }
    };
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines[i].trimmed();
        if (line.isEmpty()) continue;
        if (const auto m = marker.match(line); m.hasMatch()) {
            flushKeep();
            pending = Entry();
            pending.line = i + 1;
            pending.id = m.captured(1);
            pending.name = m.captured(2).trimmed();
            for (const QString &a : m.captured(3).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                const QString x = a.trimmed();
                if (x == QLatin1String("paused")) pending.paused = true;
                else if (x.startsWith(QLatin1String("in box "))) { pending.where = QStringLiteral("box"); pending.target = x.mid(7).trimmed(); }
                else if (x.startsWith(QLatin1String("in container "))) { pending.where = QStringLiteral("container"); pending.target = x.mid(13).trimmed(); }
            }
            havePending = true;
            continue;
        }
        QString body = line;
        bool commented = false;
        if (body.startsWith(QLatin1Char('#'))) {
            // A paused job's line is commented out; other comments are just comments
            if (!havePending || !pending.paused) continue;
            body = body.mid(1).trimmed();
            if (body.startsWith(QLatin1Char('('))) continue;
            commented = true;
        }
        if (!commented && env.match(body).hasMatch()) {
            const QString var = body.section(QLatin1Char('='), 0, 0).trimmed();
            if (var == QLatin1String("MAILTO")) notes->append(tr("line %1: MAILTO is left out. Zirah shows a notification when a job doesn’t finish, and keeps its output in the log.").arg(i + 1));
            else notes->append(tr("line %1: %2 is left out; set it in the command, or in Control Panel › Environment & Aliases.").arg(i + 1).arg(var));
            continue;
        }
        Entry e = havePending ? pending : Entry();
        havePending = false;
        e.line = i + 1;
        if (commented) e.paused = true;
        QString command;
        const Parsed p = parseCronLine(body, &command);
        if (!p.ok) { problems->append(tr("line %1: %2").arg(i + 1).arg(p.error)); continue; }
        if (command.isEmpty()) { problems->append(tr("line %1: there’s no command.").arg(i + 1)); continue; }
        e.schedule = p.schedule;
        e.command = command;
        static const QRegularExpression five(QStringLiteral("^(\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+|@\\S+)"));
        e.cronText = five.match(body).captured(1);
        entries->append(e);
    }
    flushKeep();
    return problems->isEmpty();
}

QString nameFor(const QString &command)
{
    QString n = command.simplified();
    if (n.size() > 48) n = n.left(46) + QStringLiteral("…");
    return n;
}

// Makes your jobs what the entries say. Returns false if nothing was changed.
bool apply(const QList<Entry> &entries, bool askBeforeDeleting)
{
    QHash<QString, Job> have;
    for (const Job &j : loadJobs(false)) have.insert(j.id, j);
    QStringList taken = have.keys();
    QSet<QString> kept;
    QList<Job> toWrite;
    int added = 0, changed = 0;
    for (const Entry &e : entries) {
        if (!e.id.isEmpty() && have.contains(e.id) && !kept.contains(e.id)) {
            kept.insert(e.id);
            if (e.keep) continue;
            Job j = have.value(e.id);
            const Job before = j;
            j.schedule = e.schedule;
            j.command = e.command;
            j.paused = e.paused;
            j.where = e.where;
            j.target = e.target;
            if (!e.name.isEmpty()) j.name = e.name;
            if (j.schedule == before.schedule && j.command == before.command && j.paused == before.paused && j.where == before.where && j.target == before.target && j.name == before.name)
                continue;
            if (!(j.schedule == before.schedule)) { j.typed = e.cronText; j.typedAs = QStringLiteral("cron"); }
            toWrite << j;
            ++changed;
            continue;
        }
        if (e.keep) continue;
        Job j;
        j.name = e.name.isEmpty() ? nameFor(e.command) : e.name;
        j.id = makeId(j.name, taken);
        taken << j.id;
        j.command = e.command;
        j.schedule = e.schedule;
        j.typed = e.cronText;
        j.typedAs = QStringLiteral("cron");
        j.paused = e.paused;
        j.where = e.where;
        j.target = e.target;
        j.source = QStringLiteral("crontab");
        j.sourceDetail = e.cronText + QLatin1Char(' ') + e.command;
        j.made = QDateTime::currentMSecsSinceEpoch();
        toWrite << j;
        ++added;
    }
    QStringList gone;
    for (const QString &id : have.keys())
        if (!kept.contains(id)) gone << id;
    if (!gone.isEmpty() && askBeforeDeleting) {
        QStringList names;
        for (const QString &id : gone) names << have.value(id).name;
        if (!askYes((gone.size() == 1 ? tr("Delete the job %1?").arg(names.first()) : tr("Delete %1 jobs: %2?").arg(gone.size()).arg(names.join(QStringLiteral(", ")))))) {
            err << tr("crontab: nothing was changed.") << Qt::endl;
            return false;
        }
    }
    QString e;
    for (const Job &j : toWrite)
        if (!applyJob(j, &e)) err << tr("crontab: %1: %2").arg(j.name, e) << Qt::endl;
    for (const QString &id : gone) deleteJob(id, &e);
    out << tr("crontab: %1 new, %2 changed, %3 deleted.").arg(added).arg(changed).arg(gone.size()) << Qt::endl;
    // Cron's jobs run whether you're logged in or not; so do these, as a job
    // made in Zirah Jobs does (it turns on "Run while logged out" the same way)
    if (added > 0 && !lingerOn() && setLinger(true, &e))
        out << tr("crontab: your jobs now run while you’re logged out too, like cron’s. Zirah Jobs can turn that off (Run while logged out).") << Qt::endl;
    return true;
}

int install(const QString &text, bool fromEdit)
{
    QList<Entry> entries;
    QStringList problems, notes;
    if (!parse(text, &entries, &problems, &notes)) {
        for (const QString &p : problems) err << "crontab: " << p << Qt::endl;
        return fromEdit ? 2 : 1;
    }
    for (const QString &n : notes) err << "crontab: " << n << Qt::endl;
    return apply(entries, true) ? 0 : 1;
}

int edit()
{
    QTemporaryFile f(QDir::tempPath() + QStringLiteral("/crontab.XXXXXX"));
    if (!f.open()) { err << tr("crontab: no room for a temporary file") << Qt::endl; return 1; }
    // Editors such as vim and sed -i save by putting a new file in its place,
    // so the file is always written and read again by its name, never
    // through this open handle (it would still show the old text).
    const QString path = f.fileName();
    f.close();
    QString text = crontabText();
    bool again = false;   // text is a failed edit, shown again
    for (;;) {
        QFile w(path);
        if (!w.open(QIODevice::WriteOnly | QIODevice::Truncate)) { err << tr("crontab: can’t write %1").arg(path) << Qt::endl; return 1; }
        w.write(text.toUtf8());
        w.close();
        QString editor = qEnvironmentVariable("VISUAL");
        if (editor.isEmpty()) editor = qEnvironmentVariable("EDITOR");
        if (editor.isEmpty()) editor = QStringLiteral("nano");
        QStringList argv = QProcess::splitCommand(editor);
        const QString program = argv.takeFirst();
        argv << path;
        const int rc = QProcess::execute(program, argv);
        if (rc < 0) { err << tr("crontab: couldn’t start %1").arg(program) << Qt::endl; return 1; }
        QFile back(path);
        if (!back.open(QIODevice::ReadOnly)) { err << tr("crontab: the edited file is gone, so nothing was changed.") << Qt::endl; return 1; }
        const QString edited = QString::fromUtf8(back.readAll());
        if (edited == text) {
            if (again) { err << tr("crontab: nothing was changed.") << Qt::endl; return 1; }
            out << tr("crontab: no changes made.") << Qt::endl;
            return 0;
        }
        const int r = install(edited, true);
        if (r != 2) return r;
        if (!askYes(tr("Edit again?"), false)) { err << tr("crontab: nothing was changed.") << Qt::endl; return 1; }
        text = edited;
        again = true;
    }
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QStringList a = app.arguments().mid(1);
    if (const int u = a.indexOf(QStringLiteral("-u")); u >= 0) {
        if (u + 1 >= a.size()) { err << "crontab: -u needs a user" << Qt::endl; return 1; }
        if (a[u + 1] != qEnvironmentVariable("USER")) { err << tr("crontab: only your own jobs. Other people’s and the system’s are in Zirah Jobs.") << Qt::endl; return 1; }
        a.remove(u, 2);
    }
    if (::geteuid() == 0) {
        err << tr("crontab: root has no crontab on Zirah. System jobs are made in Zirah Jobs (they ask for the administrator’s password).") << Qt::endl;
        return 1;
    }
    if (a == QStringList{QStringLiteral("-l")}) { out << crontabText() << Qt::flush; return 0; }
    if (a == QStringList{QStringLiteral("-e")}) return edit();
    if (a == QStringList{QStringLiteral("-r")} || a.contains(QStringLiteral("-r"))) {
        const QList<Job> all = loadJobs(false);
        if (all.isEmpty()) { out << tr("crontab: you have no jobs.") << Qt::endl; return 0; }
        if (!askYes((all.size() == 1 ? tr("Delete your one job?") : tr("Delete all %1 of your jobs?").arg(all.size())))) return 1;
        QString e;
        for (const Job &j : all) deleteJob(j.id, &e);
        out << tr("crontab: %1 deleted.").arg(all.size() == 1 ? tr("1 job") : tr("%1 jobs").arg(all.size())) << Qt::endl;
        return 0;
    }
    if ((a.size() == 1 && !a.first().startsWith(QLatin1Char('-'))) || a == QStringList{QStringLiteral("-")}) {
        QFile f;
        if (a.first() == QLatin1String("-")) { if (!f.open(stdin, QIODevice::ReadOnly)) return 1; }
        else {
            f.setFileName(a.first());
            if (!f.open(QIODevice::ReadOnly)) { err << tr("crontab: can’t read %1").arg(a.first()) << Qt::endl; return 1; }
        }
        // Read to the end: from a pipe like (crontab -l; echo LINE) | crontab -
        // one read() gets only what the first writer has sent so far.
        QByteArray data;
        for (;;) {
            const QByteArray chunk = f.read(64 * 1024);
            if (chunk.isEmpty()) break;
            data += chunk;
            if (data.size() > 4 * 1024 * 1024) { err << tr("crontab: that’s too long for a crontab") << Qt::endl; return 1; }
        }
        return install(QString::fromUtf8(data), false);
    }
    err << tr("usage: crontab -l | -e | -r [-i] | FILE | -\n"
              "Zirah's own crontab: your Zirah jobs (systemd timers), written as cron lines.") << Qt::endl;
    return 1;
}
