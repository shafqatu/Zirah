#include "runner.h"
#include "backupsecret.h"
#include "powerstate.h"
#include "travelstate.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <signal.h>
#include <sys/types.h>

namespace zirah::backup
{
namespace
{
// Stopping (systemd's KillSignal=SIGINT, Ctrl+C, the page's Stop): restic is
// asked to stop too, once, so it takes its lock off the backup before it goes.
volatile sig_atomic_t g_stop = 0;
volatile sig_atomic_t g_child = 0;
volatile sig_atomic_t g_forwarded = 0;

void onStopSignal(int)
{
    g_stop = 1;
    const pid_t child = pid_t(g_child);
    if (child > 0 && !g_forwarded) {
        g_forwarded = 1;
        ::kill(child, SIGINT);
    }
}

void catchStopSignals()
{
    struct sigaction sa = {};
    sa.sa_handler = onStopSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    for (int s : {SIGINT, SIGTERM, SIGHUP}) sigaction(s, &sa, nullptr);
}

QString tr(const char *text) { return QCoreApplication::translate("Backup", text); }
QString now() { return isoTime(QDateTime::currentDateTimeUtc()); }
}

int Runner::exec()
{
    QLockFile lock(lockPath());
    lock.setStaleLockTime(0);   // a crashed run's lock is noticed by its process being gone
    if (!lock.tryLock(0)) {
        std::fprintf(stdout, "%s\n", qPrintable(tr("A backup is running already.")));
        return Ok;
    }

    m_config = readConfig();
    m_status = readStatus();
    if (!m_config.ready) {
        // The timer runs only while backups are on; if it runs anyway, there's nothing to do (not a failure)
        if (!m_now) return Ok;
        std::fprintf(stderr, "%s\n", qPrintable(tr("Backups aren’t set up: choose where to back up in Control Panel › Backup.")));
        return NotSetUp;
    }
    const QDateTime last = parseTime(m_status.value(QLatin1String("lastSuccess")).toString());
    if (!m_now && (!m_config.enabled || !isDue(last, m_config.every, QDateTime::currentDateTimeUtc()))) return Ok;
    // Travelling (src/travel): the backup's password waits at home with the files, and a copy of what's
    // left here isn't one of them. After unpacking the next one comes by itself
    if (zirah::travel::readState().gone()) {
        if (!m_now) {
            noteMissed(QStringLiteral("travelling"));
            return Ok;
        }
        std::fprintf(stderr, "%s\n", qPrintable(tr("You’re travelling: the backup’s password waits at home, so there’s no backup until you’ve unpacked.")));
        return NoPassword;
    }
    // On battery a backup nobody asked for waits for the charger (Control Panel
    // › Power & Battery): it reads a lot and keeps the drive busy. One that's
    // more than a day late goes on with half a battery or more, so a laptop
    // that's only charged while it's off still gets its backups. The timer
    // comes every quarter of an hour: soon after it's plugged in
    if (!m_now && zirah::power::backgroundWaits()) {
        const zirah::power::Now power = zirah::power::read();
        const bool late = last.isValid() && last.secsTo(QDateTime::currentDateTimeUtc()) > qint64(m_config.every) * 60 + 24 * 3600;
        if (power.onBattery && !(late && power.percent >= 50)) {
            if (!m_status.value(QLatin1String("waitingPower")).toBool()) {
                m_status.insert(QStringLiteral("waitingPower"), true);
                writeStatus(m_status);
            }
            return Ok;
        }
    }
    m_status.remove(QStringLiteral("waitingPower"));
    // A game plays (Control Panel › Games): the next turn of the timer, after it
    if (!m_now && zirah::power::gameWaits()) return Ok;
    // On a metered network (Control Panel › Network), backups over the network
    // wait unless asked for now; backups to a drive go on as usual
    if (!m_now && m_config.kind == QLatin1String("sftp")) {
        QFile net(QStringLiteral("/run/zirah-net/network.json"));
        if (net.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(net.readAll()).object();
            if (o.value(QLatin1String("metered")).toBool() && o.value(QLatin1String("waits")).toObject().value(QLatin1String("backup")).toBool(true)) {
                m_status.insert(QStringLiteral("waitingMetered"), o.value(QLatin1String("name")).toString());
                writeStatus(m_status);
                return Ok;
            }
        }
    }
    if (m_status.contains(QLatin1String("waitingMetered"))) m_status.remove(QStringLiteral("waitingMetered"));

    int code = Ok;
    m_repo = repository(m_config, &code);
    if (m_repo.isEmpty()) {
        // The drive comes and goes: for the timer, not plugged in is no failure
        if (code == DriveMissing && !m_now) {
            noteMissed(QStringLiteral("away"));
            return Ok;
        }
        fail(explain(code, {}, m_config));
        finish();
        return code;
    }
    if (resticProgram().isEmpty()) {
        fail(explain(NoRestic, {}, m_config));
        finish();
        return NoRestic;
    }
    QString why;
    QByteArray password = readPassword(m_config.repoId, &why);
    if (password.isEmpty()) {
        fail({QStringLiteral("password-missing"), why});
        finish();
        return NoPassword;
    }
    m_env = resticEnvironment(m_repo, password);
    wipe(password);
    if (m_config.kind == QLatin1String("drive")) m_mount = driveByUuid(m_config.driveUuid).mount;

    catchStopSignals();
    m_status.insert(QStringLiteral("running"), true);
    m_status.insert(QStringLiteral("pid"), qint64(QCoreApplication::applicationPid()));
    m_status.insert(QStringLiteral("started"), now());
    m_status.insert(QStringLiteral("lastAttempt"), now());
    save(true);

    makeRoom(false);
    if (m_first && !backUpFirst() && g_stop) {
        finish();
        return 130;
    }
    bool ok = backUp();
    if (!ok && !g_stop && m_problem.kind == QLatin1String("full") && !m_mount.isEmpty()) {
        makeRoom(true);
        ok = backUp();
    }
    if (!ok && !g_stop && m_problem.kind == QLatin1String("locked")) {
        // A backup or restore that stopped half-way leaves its lock behind.
        // unlock removes only such stale locks, never one in use.
        restic(QStringList{QStringLiteral("unlock")} + extraOptions(m_config));
        ok = backUp();
    }
    if (ok && !g_stop) {
        // The partial backups made first aren't needed once the whole one is there
        if (m_first) restic(QStringList{QStringLiteral("forget"), QStringLiteral("--tag"), QStringLiteral("zirah,first")} + extraOptions(m_config));
        thinOut();
        measure();
    }
    if (m_first) {
        QJsonArray order = m_status.value(QLatin1String("first")).toArray();
        if (!order.isEmpty()) {
            QJsonObject last = order.last().toObject();
            last.insert(QStringLiteral("state"), ok ? QStringLiteral("done") : QStringLiteral("failed"));
            order.replace(order.size() - 1, last);
            m_status.insert(QStringLiteral("first"), order);
            m_status.insert(QStringLiteral("firstDone"), isoTime(QDateTime::currentDateTimeUtc()));
        }
    }
    finish();
    if (ok) return Ok;
    return g_stop ? 130 : Failed;
}

Runner::Result Runner::restic(const QStringList &args, const std::function<void(const QJsonObject &)> &handler)
{
    Result r;
    if (g_stop) {
        r.code = 130;
        return r;
    }
    QProcess p;
    p.setProcessEnvironment(m_env);
    p.start(resticProgram(), args);
    if (!p.waitForStarted(30000)) {
        r.err = p.errorString().toUtf8();
        return r;
    }
    g_forwarded = 0;
    g_child = sig_atomic_t(p.processId());
    QByteArray pending;
    auto take = [&] {
        const QByteArray out = p.readAllStandardOutput();
        if (!handler) {
            r.out += out;
            return;
        }
        pending += out;
        qsizetype nl;
        while ((nl = pending.indexOf('\n')) >= 0) {
            const QJsonDocument doc = QJsonDocument::fromJson(pending.left(nl));
            pending.remove(0, nl + 1);
            if (doc.isObject()) handler(doc.object());
        }
    };
    for (;;) {
        const bool more = p.waitForReadyRead(500);
        take();
        r.err += p.readAllStandardError();
        if (r.err.size() > 256 * 1024) r.err = r.err.right(64 * 1024);
        // A stop that came before restic's process id was known
        if (g_stop && !g_forwarded) {
            g_forwarded = 1;
            ::kill(pid_t(p.processId()), SIGINT);
        }
        if (p.state() == QProcess::NotRunning) break;
        if (!more) p.waitForFinished(250);
    }
    take();
    r.err += p.readAllStandardError();
    g_child = 0;
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : (g_stop ? 130 : -1);
    return r;
}

void Runner::onLine(const QJsonObject &o)
{
    const QString type = o.value(QLatin1String("message_type")).toString();
    if (type == QLatin1String("status")) {
        const QJsonArray current = o.value(QLatin1String("current_files")).toArray();
        m_status.insert(QStringLiteral("progress"),
                        QJsonObject{{QStringLiteral("percent"), o.value(QLatin1String("percent_done")).toDouble()},
                                    {QStringLiteral("filesDone"), o.value(QLatin1String("files_done")).toInteger()},
                                    {QStringLiteral("files"), o.value(QLatin1String("total_files")).toInteger()},
                                    {QStringLiteral("bytesDone"), o.value(QLatin1String("bytes_done")).toInteger()},
                                    {QStringLiteral("bytes"), o.value(QLatin1String("total_bytes")).toInteger()},
                                    {QStringLiteral("secondsLeft"), o.value(QLatin1String("seconds_remaining")).toInteger(-1)},
                                    {QStringLiteral("current"), current.isEmpty() ? QString() : current.first().toString()}});
        save(false);
    } else if (type == QLatin1String("error")) {
        // A file that couldn't be read (permissions, gone meanwhile): the backup goes on without it
        ++m_unreadable;
        if (m_unreadableExample.isEmpty()) m_unreadableExample = o.value(QLatin1String("item")).toString();
    } else if (type == QLatin1String("summary")) {
        m_summary = o;
    }
}

// The order after a disk warning: what can't be made again first. Each
// folder that's there becomes a backup of its own (tagged "first"), so the
// start of the copy is the part that matters; then everything, as usual.
bool Runner::backUpFirst()
{
    const QString home = QDir::homePath();
    auto here = [&home](const QStringList &rel) {
        QStringList out;
        for (const QString &r : rel)
            if (QFileInfo::exists(home + QLatin1Char('/') + r)) out << home + QLatin1Char('/') + r;
        return out;
    };
    auto xdg = [](QStandardPaths::StandardLocation l) {
        const QString p = QStandardPaths::writableLocation(l);
        return p != QDir::homePath() && QFileInfo::exists(p) ? QStringList{p} : QStringList{};
    };
    const QList<QPair<QString, QStringList>> groups{
        {QStringLiteral("keys"), here({QStringLiteral(".ssh"), QStringLiteral(".gnupg"), QStringLiteral(".local/share/keyrings"),
                                       QStringLiteral(".local/share/zirah/passwords"), QStringLiteral(".local/share/zirah/certificates"),
                                       QStringLiteral(".local/share/zirah/keyring")})},
        {QStringLiteral("documents"), xdg(QStandardPaths::DocumentsLocation)},
        {QStringLiteral("desktop"), xdg(QStandardPaths::DesktopLocation)},
        {QStringLiteral("pictures"), xdg(QStandardPaths::PicturesLocation)},
        {QStringLiteral("mail"), here({QStringLiteral(".local/share/zirah/mail")})},
    };
    QJsonArray order;
    for (const auto &g : groups)
        order.append(QJsonObject{{QStringLiteral("id"), g.first}, {QStringLiteral("state"), g.second.isEmpty() ? QStringLiteral("none") : QStringLiteral("wait")}});
    order.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("rest")}, {QStringLiteral("state"), QStringLiteral("wait")}});
    m_status.insert(QStringLiteral("first"), order);
    m_status.remove(QStringLiteral("firstDone"));
    save(true);
    bool all = true;
    for (int i = 0; i < groups.size(); ++i) {
        if (g_stop) return false;
        if (groups[i].second.isEmpty()) continue;
        QJsonObject o = order.at(i).toObject();
        o.insert(QStringLiteral("state"), QStringLiteral("run"));
        order.replace(i, o);
        m_status.insert(QStringLiteral("first"), order);
        save(true);
        const bool ok = backUp(groups[i].second, QStringLiteral("first"));
        o.insert(QStringLiteral("state"), ok ? QStringLiteral("done") : QStringLiteral("failed"));
        o.insert(QStringLiteral("bytes"), m_summary.value(QLatin1String("total_bytes_processed")).toInteger());
        order.replace(i, o);
        m_status.insert(QStringLiteral("first"), order);
        save(true);
        all = all && ok;
    }
    QJsonObject rest = order.last().toObject();
    rest.insert(QStringLiteral("state"), QStringLiteral("run"));
    order.replace(order.size() - 1, rest);
    m_status.insert(QStringLiteral("first"), order);
    save(true);
    return all;
}

bool Runner::backUp(const QStringList &paths, const QString &tag)
{
    m_summary = {};
    m_unreadable = 0;
    m_unreadableExample.clear();
    m_status.insert(QStringLiteral("phase"), QStringLiteral("backup"));
    m_status.remove(QStringLiteral("progress"));
    save(true);

    const QDateTime started = QDateTime::currentDateTimeUtc();
    QStringList args{QStringLiteral("backup"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("zirah")};
    if (!tag.isEmpty()) args << QStringLiteral("--tag") << tag;
    args += extraOptions(m_config);
    args += leaveOutArgs(m_config);
    args << QStringLiteral("--");
    if (paths.isEmpty()) args << QDir::homePath();
    else args << paths;
    const Result r = restic(args, [this](const QJsonObject &o) { onLine(o); });
    // A folder backed up first is no backup of everything: what's said about the last one waits for that
    if (!tag.isEmpty()) return r.code == 0 || r.code == 3;

    // 3: the backup was made, but some files couldn't be read
    if (r.code == 0 || r.code == 3) {
        const QString snapshot = m_summary.value(QLatin1String("snapshot_id")).toString();
        m_status.insert(QStringLiteral("lastSuccess"), isoTime(started));
        m_status.insert(QStringLiteral("lastSnapshot"), snapshot.left(8));
        m_status.insert(QStringLiteral("lastAdded"), m_summary.value(QLatin1String("data_added")).toInteger());
        m_status.insert(QStringLiteral("lastFiles"), m_summary.value(QLatin1String("files_new")).toInteger()
                                                         + m_summary.value(QLatin1String("files_changed")).toInteger());
        m_status.insert(QStringLiteral("homeBytes"), m_summary.value(QLatin1String("total_bytes_processed")).toInteger());
        if (r.code == 3 && m_unreadable > 0) {
            m_status.insert(QStringLiteral("unreadable"), m_unreadable);
            m_status.insert(QStringLiteral("unreadableExample"), m_unreadableExample);
        } else {
            m_status.remove(QStringLiteral("unreadable"));
            m_status.remove(QStringLiteral("unreadableExample"));
        }
        for (const char *k : {"lastError", "lastErrorKind", "lastErrorAt"}) m_status.remove(QLatin1String(k));
        return true;
    }
    m_problem = explain(r.code, QString::fromUtf8(r.err), m_config);
    fail(m_problem);
    if (r.code != 130) std::fprintf(stderr, "zirah-backup: %s\n%s\n", qPrintable(m_problem.words), r.err.right(2000).constData());
    return false;
}

void Runner::thinOut()
{
    const QDateTime t = QDateTime::currentDateTimeUtc();
    const QDateTime pruned = parseTime(m_status.value(QLatin1String("lastPrune")).toString());
    // Forgetting old backups is quick; freeing their space (prune) reads and
    // rewrites the index, so that's once a day
    const bool prune = !pruned.isValid() || pruned.secsTo(t) >= 23 * 3600;
    // Only Zirah Backup's own backups (tag "zirah"): Lockers' copies of
    // containers, boxes and VMs (tag "zirah-locker") are thinned by Lockers,
    // a whole copy at a time. Prune frees what either let go.
    QStringList args{QStringLiteral("forget"), QStringLiteral("--tag"), QStringLiteral("zirah"), QStringLiteral("--keep-hourly"), QStringLiteral("24"),
                     QStringLiteral("--keep-daily"), QStringLiteral("30"), QStringLiteral("--keep-weekly"), QStringLiteral("520")};
    if (prune) args << QStringLiteral("--prune");
    args += extraOptions(m_config);
    m_status.insert(QStringLiteral("phase"), prune ? QStringLiteral("prune") : QStringLiteral("thin"));
    m_status.remove(QStringLiteral("progress"));
    save(true);
    const Result r = restic(args);
    if (r.code == 0 && prune) m_status.insert(QStringLiteral("lastPrune"), isoTime(t));
    // Not a failed backup: the backup is made; this is tried again next time
    if (r.code != 0) std::fprintf(stderr, "zirah-backup: thinning out old backups didn't work:\n%s\n", r.err.right(2000).constData());
    rememberSnapshots();
}

void Runner::rememberSnapshots()
{
    // The page draws what you can go back to from these while the drive is away (your files', not Lockers' copies)
    const Result r = restic(QStringList{QStringLiteral("snapshots"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("zirah")} + extraOptions(m_config));
    if (r.code != 0) return;
    QList<qint64> times;
    for (const QJsonValue &v : QJsonDocument::fromJson(r.out).array()) {
        const QDateTime t = parseTime(v.toObject().value(QLatin1String("time")).toString());
        if (t.isValid()) times << t.toSecsSinceEpoch();
    }
    std::sort(times.begin(), times.end());
    QJsonArray list;
    for (qsizetype i = std::max<qsizetype>(0, times.size() - 2000); i < times.size(); ++i) list.append(times.at(i));
    m_status.insert(QStringLiteral("times"), list);
}

void Runner::makeRoom(bool urgent)
{
    if (m_mount.isEmpty()) return;
    QStorageInfo drive(m_mount);
    // Room for a backup: 2% of the drive, and at least 2 GB
    auto low = [&drive] {
        drive.refresh();
        return drive.bytesAvailable() < std::max<qint64>(2'000'000'000LL, drive.bytesTotal() / 50);
    };
    int removed = 0;
    for (int round = 0; round < 3 && !g_stop && ((urgent && round == 0) || low()); ++round) {
        // Your files' backups; Lockers makes room among its copies itself
        const Result list = restic(QStringList{QStringLiteral("snapshots"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("zirah")} + extraOptions(m_config));
        if (list.code != 0) break;
        QList<QPair<QDateTime, QString>> snapshots;
        for (const QJsonValue &v : QJsonDocument::fromJson(list.out).array()) {
            const QJsonObject o = v.toObject();
            snapshots.append(qMakePair(parseTime(o.value(QLatin1String("time")).toString()), o.value(QLatin1String("id")).toString()));
        }
        if (snapshots.size() < 2) break;   // never the last one
        std::sort(snapshots.begin(), snapshots.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        // The oldest tenth goes first
        const int n = std::clamp(int(snapshots.size()) / 10, 1, int(snapshots.size()) - 1);
        QStringList args{QStringLiteral("forget")};
        for (int i = 0; i < n; ++i) args << snapshots.at(i).second;
        // Only files no backup uses any more go: rewriting half-used ones would need room the drive hasn't got
        args << QStringLiteral("--prune") << QStringLiteral("--max-unused") << QStringLiteral("unlimited");
        args += extraOptions(m_config);
        m_status.insert(QStringLiteral("phase"), QStringLiteral("room"));
        m_status.remove(QStringLiteral("progress"));
        save(true);
        const Result r = restic(args);
        if (r.code != 0) {
            std::fprintf(stderr, "zirah-backup: making room didn't work:\n%s\n", r.err.right(2000).constData());
            break;
        }
        removed += n;
    }
    if (removed > 0)
        m_status.insert(QStringLiteral("thinned"), QJsonObject{{QStringLiteral("count"), removed}, {QStringLiteral("at"), now()}});
}

void Runner::measure()
{
    // How much room the backups take, for the page's bar
    qint64 bytes = -1;
    if (!m_mount.isEmpty()) {
        bytes = 0;
        QDirIterator it(m_repo, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) bytes += it.nextFileInfo().size();
    } else {
        const Result r = restic(QStringList{QStringLiteral("stats"), QStringLiteral("--json"), QStringLiteral("--mode"), QStringLiteral("raw-data")}
                                + extraOptions(m_config));
        if (r.code == 0) bytes = QJsonDocument::fromJson(r.out).object().value(QLatin1String("total_size")).toInteger(-1);
    }
    if (bytes >= 0) {
        m_status.insert(QStringLiteral("repoBytes"), bytes);
        m_status.insert(QStringLiteral("repoBytesAt"), now());
    }
}

void Runner::fail(const Problem &p)
{
    m_status.insert(QStringLiteral("lastError"), p.words);
    m_status.insert(QStringLiteral("lastErrorKind"), p.kind);
    m_status.insert(QStringLiteral("lastErrorAt"), now());
    m_status.insert(QStringLiteral("lastAttempt"), now());
    noteMissed(QStringLiteral("failed"));
}

void Runner::noteMissed(const QString &why)
{
    const QDate today = QDate::currentDate();
    const QString key = today.toString(Qt::ISODate);
    QJsonObject missed = m_status.value(QLatin1String("missed")).toObject();
    if (missed.value(key).toString() == why) return;       // (the timer comes every hour)
    for (const QString &k : missed.keys())
        if (const QDate d = QDate::fromString(k, Qt::ISODate); !d.isValid() || d.daysTo(today) > 40 || d > today) missed.remove(k);
    missed.insert(key, why);
    m_status.insert(QStringLiteral("missed"), missed);
    writeStatus(m_status);
}

void Runner::finish()
{
    for (const char *k : {"running", "pid", "phase", "progress", "started"}) m_status.remove(QLatin1String(k));
    const QDateTime last = parseTime(m_status.value(QLatin1String("lastSuccess")).toString());
    if (m_config.enabled) m_status.insert(QStringLiteral("nextRun"), isoTime(nextRun(last, m_config.every)));
    else m_status.remove(QStringLiteral("nextRun"));
    save(true);
}

void Runner::save(bool now)
{
    if (!now && m_saved.isValid() && m_saved.elapsed() < 1000) return;
    writeStatus(m_status);
    m_saved.restart();
}
}
