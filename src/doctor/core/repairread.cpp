// SPDX-License-Identifier: GPL-3.0-or-later
#include "repairread.h"
#include "findings.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>

namespace doctor::repair
{
namespace
{
struct Words
{
    Q_DECLARE_TR_FUNCTIONS(DoctorRepair)
};

QString str(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }
qint64 num(const QJsonObject &o, const char *k) { return qint64(o.value(QLatin1String(k)).toDouble()); }

int daysBetween(qint64 then, qint64 now)
{
    return int(QDateTime::fromSecsSinceEpoch(then).date().daysTo(QDateTime::fromSecsSinceEpoch(now).date()));
}
}

// ---- updates ----------------------------------------------------------------------------

Updates readUpdates(const QJsonObject &s)
{
    Updates u;
    u.here = !s.isEmpty();
    if (!u.here) return u;
    u.current = str(s, "Current");
    u.previous = str(s, "Previous");
    u.available = str(s, "Available");
    u.ready = str(s, "Ready");
    u.state = str(s, "State");
    u.error = str(s, "Error");
    u.mode = str(s, "Mode");
    u.wentBack = str(s, "WentBack");
    u.userWentBack = str(s, "UserWentBack");
    u.security = s.value(QLatin1String("Security")).toBool();
    u.lastCheck = num(s, "LastCheck");
    u.updatedAt = num(s, "UpdatedAt");
    u.history = s.value(QLatin1String("History")).toArray();
    for (const QJsonValue &v : s.value(QLatin1String("Slots")).toArray()) {
        const QJsonObject o = v.toObject();
        u.copies << Slot{str(o, "letter"), str(o, "version"), str(o, "state")};
    }
    return u;
}

Span ran(const QJsonArray &history, const QString &version)
{
    // The history is newest first: walk it oldest first
    Span span;
    if (version.isEmpty()) return span;
    for (qsizetype i = history.size() - 1; i >= 0; --i) {
        const QJsonObject e = history.at(i).toObject();
        const QString ev = str(e, "event"), v = str(e, "version");
        const qint64 t = num(e, "time");
        if (v == version && (ev == QLatin1String("installed") || ev == QLatin1String("updated") || ev == QLatin1String("tried-again"))) {
            span.from = t;
            span.to = 0;
        } else if (span.from > 0 && span.to == 0 && t >= span.from
                   && ((ev == QLatin1String("updated") && v != version)
                       || (v == version && (ev == QLatin1String("gone-back") || ev == QLatin1String("went-back"))))) {
            span.to = t;
        }
    }
    return span;
}

int failedStarts(const QString &startsLog, const QString &version)
{
    int n = 0;
    for (const QString &line : startsLog.split(u'\n')) {
        const QStringList f = line.simplified().split(u' ');
        if (f.size() >= 5 && f.at(1) == version && f.at(4) == QLatin1String("failed")) ++n;
    }
    return n;
}

// ---- backup -----------------------------------------------------------------------------

qint64 isoSeconds(const QString &text)
{
    if (text.isEmpty()) return 0;
    // restic writes nanoseconds; Qt reads at most milliseconds
    static const QRegularExpression longFraction(QStringLiteral("(\\.\\d{3})\\d+"));
    QString t = text;
    t.replace(longFraction, QStringLiteral("\\1"));
    QDateTime d = QDateTime::fromString(t, Qt::ISODateWithMs);
    if (!d.isValid()) d = QDateTime::fromString(t, Qt::ISODate);
    return d.isValid() ? d.toSecsSinceEpoch() : 0;
}

Backup readBackup(const QJsonObject &config, const QJsonObject &status)
{
    Backup b;
    const QJsonObject where = config.value(QLatin1String("where")).toObject();
    b.kind = str(where, "kind");
    const bool placed = (b.kind == QLatin1String("drive") && !str(where, "uuid").isEmpty() && !str(where, "folder").isEmpty())
                     || (b.kind == QLatin1String("sftp") && !str(where, "target").isEmpty());
    b.setUp = config.value(QLatin1String("ready")).toBool() && placed && !str(config, "repo").isEmpty();
    b.enabled = config.value(QLatin1String("enabled")).toBool(true);
    b.every = config.value(QLatin1String("every")).toInt(60) >= 1440 ? 1440 : 60;
    b.last = isoSeconds(str(status, "lastSuccess"));
    b.tried = isoSeconds(str(status, "lastAttempt"));
    // An error after the last good one still stands
    const qint64 errorAt = isoSeconds(str(status, "lastErrorAt"));
    if (errorAt > 0 && errorAt >= b.last) b.error = str(status, "lastError").left(300);
    return b;
}

// ---- crashes ----------------------------------------------------------------------------

QList<Crash> readCrashes(const QByteArray &json, qint64 since)
{
    QList<Crash> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        Crash c;
        c.exe = str(o, "exe");
        c.program = c.exe.section(u'/', -1);
        c.when = qint64(o.value(QLatin1String("time")).toDouble() / 1e6);
        c.pid = o.value(QLatin1String("pid")).toInt();
        c.signal = o.value(QLatin1String("sig")).toInt();
        c.core = str(o, "corefile") == QLatin1String("present");
        if (c.program.isEmpty() || c.when < since) continue;
        out << c;
    }
    return out;
}

QList<CrashGroup> byProgram(const QList<Crash> &crashes)
{
    QHash<QString, int> at;
    QList<CrashGroup> out;
    for (const Crash &c : crashes) {
        int i = at.value(c.program, -1);
        if (i < 0) {
            i = int(out.size());
            at.insert(c.program, i);
            out << CrashGroup{c.exe, c.program, {}, {}, 0, 0, 0, 0, false};
        }
        CrashGroup &g = out[i];
        ++g.times;
        if (c.when >= g.last) {
            g.last = c.when;
            g.pid = c.pid;
            g.signal = c.signal;
            g.core = c.core;
            g.exe = c.exe;
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const CrashGroup &a, const CrashGroup &b) {
        return a.times != b.times ? a.times > b.times : a.last > b.last;
    });
    return out;
}

// ---- shortcuts --------------------------------------------------------------------------

namespace
{
QStringList words(const QString &exec)
{
    QStringList w = QProcess::splitCommand(exec);
    // env NAME=VALUE… program
    if (!w.isEmpty() && (w.first() == QLatin1String("env") || w.first().endsWith(QLatin1String("/env")))) {
        w.removeFirst();
        while (!w.isEmpty() && (w.first().contains(u'=') || w.first().startsWith(u'-'))) w.removeFirst();
    }
    return w;
}
}

QString programOf(const QString &exec)
{
    const QStringList w = words(exec);
    return w.isEmpty() ? QString() : w.first();
}

QString flatpakOf(const QString &exec)
{
    const QStringList w = words(exec);
    if (w.size() < 3 || w.first().section(u'/', -1) != QLatin1String("flatpak") || w.at(1) != QLatin1String("run")) return {};
    for (qsizetype i = 2; i < w.size(); ++i) {
        if (w.at(i).startsWith(u'-')) continue;
        return w.at(i);
    }
    return {};
}

QList<Shortcut> brokenShortcuts(const QStringList &folders, const QString &desktopFolder,
                                const std::function<bool(const QString &)> &programHere,
                                const std::function<bool(const QString &)> &flatpakHere)
{
    QList<Shortcut> out;
    for (const QString &folder : folders) {
        const QDir dir(folder);
        for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable, QDir::Name)) {
            if (fi.isSymLink() || fi.size() > 256 * 1024) continue;
            QFile f(fi.filePath());
            if (!f.open(QIODevice::ReadOnly)) continue;
            QString name, exec, tryExec, type;
            bool hidden = false, inEntry = false;
            for (const QString &raw : QString::fromUtf8(f.readAll()).split(u'\n')) {
                const QString line = raw.trimmed();
                if (line.startsWith(u'[')) { inEntry = line == QLatin1String("[Desktop Entry]"); continue; }
                if (!inEntry) continue;
                const QString key = line.section(u'=', 0, 0).trimmed(), value = line.section(u'=', 1).trimmed();
                if (key == QLatin1String("Name")) name = value;
                else if (key == QLatin1String("Exec")) exec = value;
                else if (key == QLatin1String("TryExec")) tryExec = value;
                else if (key == QLatin1String("Type")) type = value;
                else if (key == QLatin1String("Hidden")) hidden = value == QLatin1String("true");
            }
            if (hidden || (type != QLatin1String("Application") && !type.isEmpty()) || exec.isEmpty()) continue;
            Shortcut s{fi.filePath(), name.isEmpty() ? fi.completeBaseName() : name, {}, fi.absolutePath() == QDir(desktopFolder).absolutePath()};
            const QString pak = flatpakOf(exec);
            if (!pak.isEmpty()) {
                if (flatpakHere(pak)) continue;
                s.program = pak;
            } else {
                const QString program = tryExec.isEmpty() ? programOf(exec) : tryExec;
                if (program.isEmpty() || programHere(program)) continue;
                s.program = program;
            }
            out << s;
        }
    }
    return out;
}

// ---- what the check-up says ----------------------------------------------------------------

QString whenWords(qint64 when, qint64 now)
{
    const int days = daysBetween(when, now);
    if (days <= 0) return Words::tr("today");
    if (days == 1) return Words::tr("yesterday");
    if (days < 7) return Words::tr("%n days ago", nullptr, days);
    const QDate d = QDateTime::fromSecsSinceEpoch(when).date();
    return Words::tr("on %1").arg(QLocale().toString(d, d.year() == QDateTime::fromSecsSinceEpoch(now).date().year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy")));
}

namespace
{
QString crashWhat(int signal)
{
    if (signal == 6) return Words::tr("It stopped itself after a problem it couldn’t get past.");
    if (signal == 11 || signal == 7) return Words::tr("It touched memory that wasn’t its own: a bug in the program.");
    if (signal == 9) return Words::tr("It was stopped from outside.");
    return Words::tr("It stopped unexpectedly.");
}
QString nameOf(const CrashGroup &g) { return g.app.isEmpty() ? g.program : g.app; }
// The backup's age that's worth a word: more than a week (it backs up every hour or every day)
constexpr int kBackupDays = 7;
}

QVariantList findings(const Look &l)
{
    QVariantList out;
    const Updates &u = l.updates;

    // ---- Updates: what went back by itself, what's ready, what's out
    if (u.here) {
        if (!u.wentBack.isEmpty() && u.wentBack != u.userWentBack) {
            QVariantMap f = finding(QStringLiteral("updates.wentback"), QStringLiteral("updates"), QStringLiteral("info"),
                                    Words::tr("Zirah %1 didn’t start properly, so this computer went back to %2").arg(u.wentBack, u.current),
                                    Words::tr("Nothing was lost. Updates can try it again, or wait for the next version."), 55,
                                    {action(QStringLiteral("cp:updates"), Words::tr("Open Updates"), true)});
            f.insert(QStringLiteral("short"), Words::tr("Went back to %1").arg(u.current));
            out << f;
        }
        if (!u.ready.isEmpty()) {
            QVariantMap f = finding(QStringLiteral("updates.ready"), QStringLiteral("updates"), u.security ? QStringLiteral("warn") : QStringLiteral("info"),
                                    u.security ? Words::tr("A security update is ready: Zirah %1").arg(u.ready) : Words::tr("An update is ready: Zirah %1").arg(u.ready),
                                    Words::tr("It goes in when the computer restarts. If it doesn’t start properly, the computer comes back to %1 by itself.").arg(u.current),
                                    u.security ? 80 : 40, {action(QStringLiteral("cp:updates"), Words::tr("Open Updates"), true)});
            f.insert(QStringLiteral("short"), Words::tr("Zirah %1 is ready").arg(u.ready));
            out << f;
        } else if (!u.available.isEmpty() && u.state == QLatin1String("idle")) {
            out << finding(QStringLiteral("updates.available"), QStringLiteral("updates"), u.security ? QStringLiteral("warn") : QStringLiteral("info"),
                           Words::tr("Zirah %1 is out").arg(u.available),
                           u.mode == QLatin1String("manual") ? Words::tr("Updates come only when you check, so it waits for you.")
                                                             : Words::tr("It hasn’t been downloaded yet."),
                           u.security ? 75 : 35, {action(QStringLiteral("cp:updates"), Words::tr("Open Updates"), true)});
        } else if (!u.error.isEmpty()) {
            out << finding(QStringLiteral("updates.error"), QStringLiteral("updates"), QStringLiteral("info"), Words::tr("Updates couldn’t check"), u.error, 30,
                           {action(QStringLiteral("cp:updates"), Words::tr("Open Updates"), true)});
        }
    }

    // ---- Backup
    const Backup &b = l.backup;
    if (l.backupRead) {
        if (!b.setUp) {
            QVariantMap f = finding(QStringLiteral("backup.none"), QStringLiteral("updates"), QStringLiteral("warn"), Words::tr("No backup yet"),
                                    Words::tr("If this disk fails or the computer is lost, your files go with it. Backup keeps encrypted copies on a drive or another computer."),
                                    85, {action(QStringLiteral("cp:backup"), Words::tr("Set up Backup"), true)});
            f.insert(QStringLiteral("short"), Words::tr("No backup yet"));
            out << f;
        } else {
            const int days = b.last > 0 ? daysBetween(b.last, l.now) : -1;
            if (days < 0 || days > kBackupDays) {
                QString title = days < 0 ? Words::tr("No backup has finished yet") : Words::tr("The last backup was %n days ago", nullptr, days);
                QString text = !b.error.isEmpty() ? b.error
                             : !b.enabled        ? Words::tr("Backups are switched off, so nothing new is copied.")
                             : b.kind == QLatin1String("drive") ? Words::tr("It backs up when its drive is plugged in.")
                                                                : Words::tr("It backs up when the other computer can be reached.");
                QVariantMap f = finding(QStringLiteral("backup.old"), QStringLiteral("updates"), QStringLiteral("warn"), title, text, 70,
                                        {action(QStringLiteral("do:repair:backup"), Words::tr("Back up now"), true),
                                         action(QStringLiteral("cp:backup"), Words::tr("Open Backup"))});
                f.insert(QStringLiteral("short"), days < 0 ? Words::tr("No backup yet") : Words::tr("Last backup %1").arg(whenWords(b.last, l.now)));
                out << f;
            }
        }
    }

    // ---- Crashes this week: the app, and what to do
    int shown = 0;
    for (const CrashGroup &g : l.crashes) {
        if (shown++ >= 3) break;
        const QString name = nameOf(g);
        const QString title = g.times == 1 ? Words::tr("%1 closed suddenly").arg(name)
                                           : Words::tr("%1 closed suddenly %n times this week", nullptr, g.times).arg(name);
        QString text = crashWhat(g.signal) + QLatin1Char(' ');
        text += g.times > 1 ? Words::tr("It keeps happening, so it’s likely a bug in this version: an update may fix it.")
                            : Words::tr("Once is usually nothing; if it happens again, it’s worth reporting.");
        QVariantList acts{action(QStringLiteral("app:org.zirah.Console"), Words::tr("Show in Console"), g.times == 1)};
        if (l.reports && g.core && g.signal != 9) acts << action(QStringLiteral("do:repair:report:%1").arg(g.pid), Words::tr("Report it…"), g.times > 1);
        QVariantMap f = finding(QStringLiteral("updates.crash.") + g.program, QStringLiteral("updates"), QStringLiteral("info"), title, text,
                                g.times > 1 ? 45 : 20, acts);
        out << f;
    }

    // ---- Shortcuts that lead nowhere
    if (!l.shortcuts.isEmpty()) {
        QStringList names;
        for (const Shortcut &s : l.shortcuts) names << s.name;
        const int n = int(l.shortcuts.size());
        QVariantMap f = finding(QStringLiteral("updates.shortcuts"), QStringLiteral("updates"), QStringLiteral("warn"),
                                n == 1 ? Words::tr("A shortcut leads nowhere") : Words::tr("%n shortcuts lead nowhere", nullptr, n),
                                (n == 1 ? Words::tr("“%1”: the program it starts isn’t on this computer any more.")
                                        : Words::tr("%1: the programs they start aren’t on this computer any more."))
                                    .arg(n == 1 ? names.first() : QLocale().createSeparatedList(names.mid(0, 4))),
                                25, {action(QStringLiteral("go:repair"), n == 1 ? Words::tr("See it") : Words::tr("See them"), true)});
        f.insert(QStringLiteral("short"), n == 1 ? Words::tr("1 shortcut leads nowhere") : Words::tr("%n shortcuts lead nowhere", nullptr, n));
        out << f;
    }
    return out;
}

QVariantList fine(const Look &l)
{
    QVariantList out;
    const QString area = QStringLiteral("updates");
    if (l.updates.here && l.updates.ready.isEmpty() && l.updates.available.isEmpty() && l.updates.error.isEmpty())
        out << doctor::fine(area, Words::tr("Zirah %1 is up to date").arg(l.updates.current));
    if (l.sealed) out << doctor::fine(area, Words::tr("The seal checks out: the system is exactly as signed"));
    if (l.backupRead && l.backup.setUp && l.backup.last > 0 && daysBetween(l.backup.last, l.now) <= kBackupDays)
        out << doctor::fine(area, Words::tr("Backed up %1").arg(whenWords(l.backup.last, l.now)));
    if (l.crashesRead && l.crashes.isEmpty()) out << doctor::fine(area, Words::tr("No app crashed this week"));
    if (l.shortcuts.isEmpty()) out << doctor::fine(area, Words::tr("Every shortcut leads somewhere"));
    return out;
}

QVariantMap glance(const Look &l)
{
    QVariantList lines;
    QString worst = QStringLiteral("ok");
    auto line = [&](const QString &tone, const QString &text) {
        lines << QVariantMap{{QStringLiteral("tone"), tone}, {QStringLiteral("text"), text}};
        if (tone == QLatin1String("warn") || tone == QLatin1String("bad")) worst = QStringLiteral("warn");
    };
    const Updates &u = l.updates;
    if (!u.here)
        line(QStringLiteral("none"), l.sealed ? Words::tr("Sealed system") : Words::tr("A development build, not sealed"));
    else if (!u.ready.isEmpty())
        line(u.security ? QStringLiteral("warn") : QStringLiteral("info"), Words::tr("Zirah %1 · %2 is ready").arg(u.current, u.ready));
    else
        line(l.sealed ? QStringLiteral("ok") : QStringLiteral("info"), l.sealed ? Words::tr("Zirah %1 · sealed").arg(u.current) : Words::tr("Zirah %1").arg(u.current));

    const Backup &b = l.backup;
    if (!b.setUp) line(QStringLiteral("warn"), Words::tr("No backup yet"));
    else if (b.last <= 0) line(QStringLiteral("warn"), Words::tr("No backup has finished yet"));
    else line(daysBetween(b.last, l.now) > kBackupDays ? QStringLiteral("warn") : QStringLiteral("ok"), Words::tr("Backed up %1").arg(whenWords(b.last, l.now)));

    if (!l.crashesRead) {
        line(QStringLiteral("none"), Words::tr("Crashes not known"));
    } else {
        int n = 0;
        for (const CrashGroup &g : l.crashes) n += g.times;
        line(n == 0 ? QStringLiteral("ok") : QStringLiteral("info"),
             n == 0 ? Words::tr("No crashes this week") : n == 1 ? Words::tr("1 crash this week") : Words::tr("%n crashes this week", nullptr, n));
    }
    QString foot;
    if (u.here) foot = !u.ready.isEmpty() ? Words::tr("Restart to finish the update") : !u.available.isEmpty() ? Words::tr("Zirah %1 is out").arg(u.available)
                                                                                          : Words::tr("Up to date");
    return {{QStringLiteral("tone"), worst}, {QStringLiteral("toneText"), worst == QLatin1String("ok") ? Words::tr("Fine", "result") : Words::tr("Worth a look")},
            {QStringLiteral("foot"), foot}, {QStringLiteral("lines"), lines}};
}
}
