#include "backupsettings.h"
#include "powerstate.h"
#include "../backup/backupsecret.h"
#include "opener.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>

namespace fb = zirah::backup;

namespace
{
constexpr int kMaxFound = 300;     // search results shown
constexpr int kListCache = 48;     // folders kept listed, for going back and forth

QString parentOf(const QString &path)
{
    const qsizetype slash = path.lastIndexOf(u'/');
    return slash <= 0 ? QStringLiteral("/") : path.left(slash);
}

QString relOf(const QString &path, const QString &root)
{
    if (path == root) return {};
    if (path.startsWith(root + u'/')) return path.mid(root.size() + 1);
    return path;
}

// Where a path in a backup is today: the backup's home folder (another
// computer's, or a renamed account's) stands for this one
QString todayPath(const QString &path, const QString &root)
{
    const QString home = QDir::homePath();
    if (path == root) return home;
    if (path.startsWith(root + u'/')) return home + path.mid(root.size());
    return path;
}

QString kindOf(const QString &name)
{
    static const QMimeDatabase db;
    const QMimeType type = db.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    if (type.name().startsWith(QLatin1String("image/"))) return QStringLiteral("image");
    if (type.name() == QLatin1String("application/pdf")) return QStringLiteral("pdf");
    if (type.inherits(QStringLiteral("text/plain"))) return QStringLiteral("text");
    return QStringLiteral("doc");
}

// One line of `restic ls --json` / `restic find --json`
QVariantMap nodeEntry(const QJsonObject &o, const QString &root)
{
    const QString path = o.value(QLatin1String("path")).toString();
    QString name = o.value(QLatin1String("name")).toString();
    if (name.isEmpty()) name = path.mid(path.lastIndexOf(u'/') + 1);
    const QString type = o.value(QLatin1String("type")).toString();
    const bool dir = type == QLatin1String("dir");
    const QDateTime mtime = fb::parseTime(o.value(QLatin1String("mtime")).toString());
    return {{QStringLiteral("name"), name},
            {QStringLiteral("path"), path},
            {QStringLiteral("rel"), relOf(path, root)},
            {QStringLiteral("folder"), relOf(parentOf(path), root)},
            {QStringLiteral("type"), type},
            {QStringLiteral("dir"), dir},
            {QStringLiteral("size"), double(o.value(QLatin1String("size")).toInteger())},
            {QStringLiteral("mtime"), mtime.isValid() ? double(mtime.toMSecsSinceEpoch()) : 0.0},
            {QStringLiteral("mode"), int(o.value(QLatin1String("mode")).toInteger() & 0777)},
            {QStringLiteral("kind"), dir ? QStringLiteral("folder") : kindOf(name)},
            {QStringLiteral("hidden"), name.startsWith(u'.')}};
}

// Folders first, hidden ones last, names as people sort them ("File 2" before "File 10")
void sortEntries(QVariantList &list)
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(list.begin(), list.end(), [&collator](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const bool hx = x.value(QStringLiteral("hidden")).toBool(), hy = y.value(QStringLiteral("hidden")).toBool();
        if (hx != hy) return !hx;
        const bool dx = x.value(QStringLiteral("dir")).toBool(), dy = y.value(QStringLiteral("dir")).toBool();
        if (dx != dy) return dx;
        return collator.compare(x.value(QStringLiteral("name")).toString(), y.value(QStringLiteral("name")).toString()) < 0;
    });
}

bool taken(const QString &path)
{
    const QFileInfo fi(path);
    return fi.exists() || fi.isSymLink();
}

// A name in `dir` that nothing has: the name itself if it's free, else
// "Return 2025 (27 Nov).pdf", then with the time, then numbered. A folder
// (or ".bashrc") keeps its whole name in front of the date.
QString freeName(const QString &dir, const QString &name, bool folder, const QString &tag, const QString &time)
{
    if (!taken(dir + u'/' + name)) return name;
    const qsizetype dot = folder ? -1 : name.lastIndexOf(u'.');
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString ext = dot > 0 ? name.mid(dot) : QString();
    const QString dated = stem + QStringLiteral(" (") + tag + u')' + ext;
    if (!taken(dir + u'/' + dated)) return dated;
    const QString timed = stem + QStringLiteral(" (") + tag + u' ' + time + u')' + ext;
    if (!taken(dir + u'/' + timed)) return timed;
    for (int i = 2;; ++i) {
        const QString numbered = stem + QStringLiteral(" (") + tag + u' ' + time + QStringLiteral(") ") + QString::number(i) + ext;
        if (!taken(dir + u'/' + numbered)) return numbered;
    }
}

// The file as it was: its permissions and when it was changed
void keepFacts(const QString &path, const QVariantMap &e)
{
    const QByteArray p = QFile::encodeName(path);
    const int mode = e.value(QStringLiteral("mode")).toInt();
    if (mode > 0) ::chmod(p.constData(), mode_t(mode));
    const double ms = e.value(QStringLiteral("mtime")).toDouble();
    if (ms > 0) {
        timespec times[2];
        times[0].tv_sec = 0;
        times[0].tv_nsec = UTIME_OMIT;   // when it was last opened: leave
        times[1].tv_sec = time_t(std::floor(ms / 1000.0));
        times[1].tv_nsec = long(std::fmod(ms, 1000.0) * 1000000.0);
        ::utimensat(AT_FDCWD, p.constData(), times, 0);
    }
}

bool isBackupProcess(qint64 pid)
{
    if (pid <= 0) return false;
    QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
    return comm.open(QIODevice::ReadOnly) && comm.readAll().trimmed() == "zirah-backup";
}

QString folderWords(const QString &dir)
{
    const QString home = QDir::homePath();
    if (dir == home) return BackupSettings::tr("your home folder");
    return QStringLiteral("“%1”").arg(QFileInfo(dir).fileName());
}
}   // namespace

BackupSettings::BackupSettings(QObject *parent) : QObject(parent)
{
    // Drives come and go; the desktop mounts them (there's no signal for that here)
    m_poll.setInterval(3000);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        refreshDrives();
        if (m_status.value(QStringLiteral("running")).toBool() || m_status.value(QStringLiteral("starting")).toBool()) readStatus();
    });
    // The status file is replaced whole (renamed over), so its folder is watched; changes come in bursts
    m_statusSoon.setSingleShot(true);
    m_statusSoon.setInterval(150);
    connect(&m_statusSoon, &QTimer::timeout, this, [this] {
        readStatus();
        watchStatus();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_statusSoon, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_statusSoon, qOverload<>(&QTimer::start));
    reload();
    readStatus();
}

BackupSettings::~BackupSettings()
{
    setKeepEscape(false);
    // restic stops cleanly on SIGINT (taking its lock off the backup); the
    // processes' own destructors would kill them outright
    const QList<QProcess *> running = findChildren<QProcess *>();
    for (QProcess *p : running) {
        QObject::disconnect(p, nullptr, this, nullptr);
        if (p->state() != QProcess::NotRunning) ::kill(pid_t(p->processId()), SIGINT);
    }
    for (QProcess *p : running) p->waitForFinished(2000);
    if (m_job && !m_job->part.isEmpty()) QFile::remove(m_job->part);
}

// ---- the page ---------------------------------------------------------------------------------------------------

void BackupSettings::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    if (on) {
        refresh();
        watchStatus();
        m_poll.start();
        if (m_snapshots.isEmpty()) loadSnapshots();
    } else {
        m_poll.stop();
        setKeepEscape(false);
    }
    emit activeChanged();
}

void BackupSettings::setKeepEscape(bool on)
{
    if (on == m_keepEscape) return;
    m_keepEscape = on;
    if (on) QCoreApplication::instance()->installEventFilter(this);
    else QCoreApplication::instance()->removeEventFilter(this);
    emit keepEscapeChanged();
}

bool BackupSettings::eventFilter(QObject *watched, QEvent *event)
{
    // A dialog of this page is open: Escape is its, to close it. Taking the
    // key away from the window's Escape shortcut (back to all settings)
    // sends it on as an ordinary key press, to the dialog.
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        event->accept();
        return true;
    }
    return QObject::eventFilter(watched, event);
}

void BackupSettings::refresh()
{
    reload();
    refreshDrives();
    readStatus();
}

void BackupSettings::reload()
{
    m_config = fb::readConfig();
    emit changed();
}

QString BackupSettings::hostName() const { return fb::hostFolderName(); }

QString BackupSettings::program()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("zirah-backup"));
    return found.isEmpty() ? QStringLiteral("/usr/bin/zirah-backup") : found;
}

QVariantMap BackupSettings::where() const
{
    QVariantMap w{{QStringLiteral("kind"), m_config.kind}, {QStringLiteral("plugged"), m_plugged}};
    if (m_config.kind == QLatin1String("drive")) {
        const QString label = m_config.driveLabel.isEmpty() ? tr("Backup drive") : m_config.driveLabel;
        w.insert(QStringLiteral("label"), label);
        w.insert(QStringLiteral("usb"), m_config.driveUsb);
        w.insert(QStringLiteral("place"), (m_config.driveUsb ? tr("USB drive “%1”") : tr("Drive “%1”")).arg(label));
        w.insert(QStringLiteral("size"), double(m_drive.mount.isEmpty() ? m_config.driveSize : m_drive.size));
        w.insert(QStringLiteral("total"), double(m_drive.size));
        w.insert(QStringLiteral("free"), double(m_drive.free));
        w.insert(QStringLiteral("mount"), m_drive.mount);
        w.insert(QStringLiteral("uuid"), m_config.driveUuid);
        w.insert(QStringLiteral("folder"), m_config.driveFolder);
    } else if (m_config.kind == QLatin1String("sftp")) {
        const QString host = fb::serverName(m_config.sftp);
        w.insert(QStringLiteral("label"), host);
        w.insert(QStringLiteral("place"), host);
        w.insert(QStringLiteral("host"), host);
        w.insert(QStringLiteral("target"), m_config.sftp);
    }
    return w;
}

void BackupSettings::setBusy(const QString &what)
{
    if (what == m_busy) return;
    m_busy = what;
    emit changed();
}

void BackupSettings::setError(const QString &words, const QString &kind)
{
    m_error = words;
    m_errorKind = kind;
    emit changed();
}

void BackupSettings::clearError()
{
    if (m_error.isEmpty() && m_errorKind.isEmpty()) return;
    setError({}, {});
}

fb::Problem BackupSettings::problem(int code, const QByteArray &err) const
{
    if (code == -2) return {QStringLiteral("no-tool"), tr("Zirah Backup’s helper (zirah-backup) isn’t installed.")};
    return fb::explain(code, QString::fromUtf8(err), m_config);
}

// ---- processes --------------------------------------------------------------------------------------------------

QProcess *BackupSettings::spawn(const QString &program, const QStringList &args, Done done, const QString &outFile, const QByteArray &input)
{
    auto *p = new QProcess(this);
    if (!outFile.isEmpty()) p->setStandardOutputFile(outFile, QIODevice::Truncate);
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus status) {
        const QByteArray out = p->readAllStandardOutput();
        const QByteArray err = p->readAllStandardError();
        p->deleteLater();
        if (done) done(status == QProcess::NormalExit ? code : -1, out, err);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (done) done(-2, {}, p->errorString().toUtf8());
    });
    p->start(program, args);
    if (!input.isEmpty()) p->write(input);
    p->closeWriteChannel();
    return p;
}

void BackupSettings::cancel(QPointer<QProcess> &p)
{
    if (!p) return;
    QProcess *q = p;
    p.clear();
    QObject::disconnect(q, nullptr, this, nullptr);
    if (q->state() == QProcess::NotRunning) {
        q->deleteLater();
        return;
    }
    connect(q, &QProcess::finished, q, &QObject::deleteLater);
    // restic stops cleanly on SIGINT, taking its lock off the backup
    ::kill(pid_t(q->processId()), SIGINT);
}

// ---- status -----------------------------------------------------------------------------------------------------

void BackupSettings::watchStatus()
{
    const QString file = fb::statusPath();
    const QString dir = QFileInfo(file).absolutePath();
    QDir().mkpath(dir);
    if (!m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    if (QFileInfo::exists(file) && !m_watcher.files().contains(file)) m_watcher.addPath(file);
}

void BackupSettings::readStatus()
{
    const QJsonObject s = fb::readStatus();
    auto ms = [&s](const char *key) {
        const QDateTime t = fb::parseTime(s.value(QLatin1String(key)).toString());
        return t.isValid() ? double(t.toMSecsSinceEpoch()) : 0.0;
    };
    bool running = s.value(QLatin1String("running")).toBool();
    // A backup that crashed can't say it stopped: is it still there?
    if (running) running = isBackupProcess(s.value(QLatin1String("pid")).toInteger());
    if (running) m_startingUntil = {};
    const bool starting = !running && m_startingUntil.isValid() && QDateTime::currentDateTimeUtc() < m_startingUntil;

    const QJsonObject p = s.value(QLatin1String("progress")).toObject();
    const QJsonObject thinned = s.value(QLatin1String("thinned")).toObject();
    QVariantList times;
    for (const QJsonValue &v : s.value(QLatin1String("times")).toArray()) times << double(v.toInteger()) * 1000.0;
    const QDateTime last = fb::parseTime(s.value(QLatin1String("lastSuccess")).toString());
    const QDateTime thinnedAt = fb::parseTime(thinned.value(QLatin1String("at")).toString());

    QVariantMap m{
        {QStringLiteral("running"), running},
        {QStringLiteral("starting"), starting},
        {QStringLiteral("phase"), running ? s.value(QLatin1String("phase")).toString() : QString()},
        {QStringLiteral("hasProgress"), running && !p.isEmpty()},
        {QStringLiteral("percent"), p.value(QLatin1String("percent")).toDouble()},
        {QStringLiteral("filesDone"), double(p.value(QLatin1String("filesDone")).toInteger())},
        {QStringLiteral("files"), double(p.value(QLatin1String("files")).toInteger())},
        {QStringLiteral("bytesDone"), double(p.value(QLatin1String("bytesDone")).toInteger())},
        {QStringLiteral("bytes"), double(p.value(QLatin1String("bytes")).toInteger())},
        {QStringLiteral("secondsLeft"), double(p.value(QLatin1String("secondsLeft")).toInteger(-1))},
        {QStringLiteral("current"), p.value(QLatin1String("current")).toString()},
        {QStringLiteral("lastSuccess"), ms("lastSuccess")},
        {QStringLiteral("lastAttempt"), ms("lastAttempt")},
        {QStringLiteral("lastError"), s.value(QLatin1String("lastError")).toString()},
        {QStringLiteral("lastErrorKind"), s.value(QLatin1String("lastErrorKind")).toString()},
        {QStringLiteral("lastErrorAt"), ms("lastErrorAt")},
        // Due, and waiting for the charger (src/backup/runner.cpp)
        {QStringLiteral("waitingPower"), s.value(QLatin1String("waitingPower")).toBool() && zirah::power::read().onBattery},
        {QStringLiteral("lastAdded"), double(s.value(QLatin1String("lastAdded")).toInteger(-1))},
        {QStringLiteral("lastFiles"), double(s.value(QLatin1String("lastFiles")).toInteger(-1))},
        {QStringLiteral("homeBytes"), double(s.value(QLatin1String("homeBytes")).toInteger())},
        {QStringLiteral("repoBytes"), double(s.value(QLatin1String("repoBytes")).toInteger(-1))},
        {QStringLiteral("unreadable"), s.value(QLatin1String("unreadable")).toInt()},
        {QStringLiteral("unreadableExample"), s.value(QLatin1String("unreadableExample")).toString()},
        {QStringLiteral("thinnedCount"), thinned.value(QLatin1String("count")).toInt()},
        {QStringLiteral("thinnedAt"), thinnedAt.isValid() ? double(thinnedAt.toMSecsSinceEpoch()) : 0.0},
        {QStringLiteral("times"), times},
        // When the timer next finds one due: from the settings as they are now
        {QStringLiteral("nextRun"), m_config.ready && m_config.enabled ? double(fb::nextRun(last, m_config.every).toMSecsSinceEpoch()) : 0.0},
    };
    const bool ended = m_wasRunning && !running && !starting;
    m_wasRunning = running || starting;
    m_status = m;
    emit statusChanged();
    if (ended) {
        refreshDrives();   // the free space moved
        loadSnapshots();
    }
}

void BackupSettings::refreshDrives()
{
    const QString mine = fb::hostFolderName();
    const bool onDrive = m_config.ready && m_config.kind == QLatin1String("drive");
    QVariantList list;
    for (const fb::Drive &d : fb::removableDrives()) {
        QVariantList backups;
        bool hasMine = false;
        const QDir folder(d.mount + u'/' + QString::fromLatin1(fb::kDriveFolder));
        for (const QString &name : folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            // A restic repository has a "config" file at its top
            if (!QFileInfo::exists(folder.filePath(name) + QStringLiteral("/config"))) continue;
            backups << QVariantMap{{QStringLiteral("folder"), QString::fromLatin1(fb::kDriveFolder) + u'/' + name},
                                   {QStringLiteral("name"), name},
                                   {QStringLiteral("mine"), name == mine}};
            hasMine = hasMine || name == mine;
        }
        list << QVariantMap{{QStringLiteral("uuid"), d.uuid},          {QStringLiteral("label"), d.label},
                            {QStringLiteral("mount"), d.mount},        {QStringLiteral("size"), double(d.size)},
                            {QStringLiteral("free"), double(d.free)},  {QStringLiteral("fsType"), d.fsType},
                            {QStringLiteral("readOnly"), d.readOnly},  {QStringLiteral("usb"), d.usb},
                            {QStringLiteral("backups"), backups},      {QStringLiteral("hasMine"), hasMine},
                            {QStringLiteral("current"), onDrive && d.uuid == m_config.driveUuid}};
    }
    if (list != m_drives) {
        m_drives = list;
        emit drivesChanged();
    }

    const fb::Drive drive = onDrive ? fb::driveByUuid(m_config.driveUuid) : fb::Drive{};
    const bool plugged = (m_config.ready && m_config.kind == QLatin1String("sftp")) || !drive.mount.isEmpty();
    // Free space to the megabyte: a backup writing doesn't redraw the page each poll for nothing
    const bool moved = plugged != m_plugged || drive.mount != m_drive.mount || drive.free / 1000000 != m_drive.free / 1000000;
    const bool cameBack = plugged && !m_plugged;
    m_plugged = plugged;
    m_drive = drive;
    if (moved) emit changed();
    if (cameBack && m_config.ready && m_active) loadSnapshots();
}

void BackupSettings::loadSnapshots()
{
    if (!m_config.ready || !m_plugged) return;
    cancel(m_snapProc);
    m_loadingSnapshots = true;
    m_snapshotsError.clear();
    emit snapshotsChanged();
    // Your files' backups only: Lockers' copies (tag zirah-locker) are in Lockers › Copies
    m_snapProc = tool({QStringLiteral("restic"), QStringLiteral("snapshots"), QStringLiteral("--json"), QStringLiteral("--tag"), QStringLiteral("zirah")},
                      [this](int code, const QByteArray &out, const QByteArray &err) {
        m_loadingSnapshots = false;
        if (code != 0) {
            m_snapshotsError = problem(code, err).words;
            emit snapshotsChanged();
            return;
        }
        QVariantList list;
        for (const QJsonValue &v : QJsonDocument::fromJson(out).array()) {
            const QJsonObject o = v.toObject();
            const QDateTime t = fb::parseTime(o.value(QLatin1String("time")).toString());
            if (!t.isValid()) continue;
            const QJsonArray paths = o.value(QLatin1String("paths")).toArray();
            const QString id = o.value(QLatin1String("id")).toString();
            const QString shortId = o.value(QLatin1String("short_id")).toString();
            list << QVariantMap{{QStringLiteral("id"), id},
                                {QStringLiteral("short"), shortId.isEmpty() ? id.left(8) : shortId},
                                {QStringLiteral("time"), double(t.toMSecsSinceEpoch())},
                                {QStringLiteral("root"), paths.isEmpty() ? QDir::homePath() : paths.first().toString()},
                                {QStringLiteral("host"), o.value(QLatin1String("hostname")).toString()}};
        }
        std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value(QStringLiteral("time")).toDouble() < b.toMap().value(QStringLiteral("time")).toDouble();
        });
        m_snapshots = list;
        emit snapshotsChanged();
    });
}

// ---- setting up -------------------------------------------------------------------------------------------------

void BackupSettings::setUpDrive(const QString &uuid) { init({QStringLiteral("--drive"), uuid}, {}); }

void BackupSettings::useDrive(const QString &uuid, const QString &folder, const QString &password)
{
    init({QStringLiteral("--drive"), uuid, QStringLiteral("--folder"), folder, QStringLiteral("--existing")}, password.toUtf8());
}

void BackupSettings::setUpServer(const QString &target) { init({QStringLiteral("--sftp"), target}, {}); }

void BackupSettings::useServer(const QString &target, const QString &password)
{
    init({QStringLiteral("--sftp"), target, QStringLiteral("--existing")}, password.toUtf8());
}

void BackupSettings::retypePassword(const QString &password)
{
    if (m_config.kind == QLatin1String("drive")) useDrive(m_config.driveUuid, m_config.driveFolder, password);
    else if (m_config.kind == QLatin1String("sftp")) useServer(m_config.sftp, password);
}

QString BackupSettings::serverTarget(const QString &login, const QString &folder) const
{
    const QString who = login.trimmed();
    const QString where = folder.trimmed();
    // you@computer (or just the computer), and a folder there
    static const QRegularExpression loginShape(QStringLiteral("^([A-Za-z0-9._-]+@)?[A-Za-z0-9.-]+$"));
    if (!loginShape.match(who).hasMatch() || where.isEmpty() || where.contains(u'\n')) return {};
    return QStringLiteral("sftp:") + who + u':' + where;
}

void BackupSettings::init(const QStringList &args, QByteArray password)
{
    if (!m_busy.isEmpty()) {
        fb::wipe(password);
        return;
    }
    clearError();
    setBusy(QStringLiteral("setup"));
    const bool existing = args.contains(QStringLiteral("--existing"));
    QByteArray input;
    if (existing) input = password + '\n';
    fb::wipe(password);
    spawn(program(), QStringList{QStringLiteral("init")} + args, [this, existing](int code, const QByteArray &out, const QByteArray &err) {
        setBusy({});
        if (code != 0) {
            // zirah-backup says what went wrong, in plain words, on its last line
            const QStringList lines = QString::fromUtf8(err).split(u'\n', Qt::SkipEmptyParts);
            const QString kind = code == fb::Exists ? QStringLiteral("exists") : problem(code, err).kind;
            setError(lines.isEmpty() ? problem(code, err).words : lines.last().trimmed(), kind);
            return;
        }
        reload();
        m_snapshots.clear();
        m_listCache.clear();
        m_listOrder.clear();
        emit snapshotsChanged();
        refreshDrives();
        readStatus();
        applyTimer();
        if (!existing) {
            QByteArray password = out.left(out.indexOf('\n')).trimmed();
            emit passwordShown(QString::fromUtf8(password), true);
            fb::wipe(password);
        } else {
            emit message(tr("Zirah backs up there from now on."));
        }
        emit setUpDone();
        backUpNow();
    }, {}, input);
    fb::wipe(input);
}

// ---- what and when ----------------------------------------------------------------------------------------------

void BackupSettings::applyTimer()
{
    // The timer only starts zirah-backup, which reads the settings itself; it's on while backups are
    const bool on = m_config.ready && m_config.enabled;
    spawn(QStringLiteral("systemctl"),
          {QStringLiteral("--user"), on ? QStringLiteral("enable") : QStringLiteral("disable"), QStringLiteral("--now"), QStringLiteral("zirah-backup.timer")},
          [this, on](int code, const QByteArray &, const QByteArray &err) {
              if (code == 0) return;
              const QString why = QString::fromUtf8(err).trimmed();
              setError(on ? tr("Backups couldn’t be turned on: %1").arg(why) : tr("Backups couldn’t be turned off: %1").arg(why));
          });
}

void BackupSettings::setEvery(int minutes)
{
    fb::Config c = fb::readConfig();
    c.enabled = minutes > 0;
    if (minutes > 0) c.every = minutes >= 1440 ? 1440 : 60;
    QString why;
    if (!fb::writeConfig(c, &why)) {
        setError(tr("The setting couldn’t be saved: %1").arg(why));
        return;
    }
    m_config = c;
    emit changed();
    readStatus();   // the next one moves
    if (m_config.ready) applyTimer();
}

QVariantList BackupSettings::homeFolders() const
{
    QVariantList out;
    // Hidden folders (apps' settings) are always backed up: they're small and hard to make again
    const QFileInfoList folders = QDir::home().entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    for (const QFileInfo &fi : folders) {
        if (fi.isSymLink()) continue;
        out << QVariantMap{{QStringLiteral("rel"), fi.fileName()},
                           {QStringLiteral("name"), fi.fileName()},
                           {QStringLiteral("leftOut"), m_config.leaveOut.contains(fi.fileName())}};
    }
    return out;
}

void BackupSettings::setLeaveOut(const QStringList &topLevel)
{
    fb::Config c = fb::readConfig();
    QStringList list;
    // Deeper ones (set by hand in backup.json) stay
    for (const QString &rel : c.leaveOut)
        if (rel.contains(u'/')) list << rel;
    for (const QString &rel : topLevel) {
        const QString clean = QDir::cleanPath(rel);
        if (clean.isEmpty() || clean.contains(u'/') || clean.startsWith(u'.') || list.contains(clean)) continue;
        list << clean;
    }
    c.leaveOut = list;
    QString why;
    if (!fb::writeConfig(c, &why)) {
        setError(tr("The setting couldn’t be saved: %1").arg(why));
        return;
    }
    m_config = c;
    emit changed();
}

// ---- running ----------------------------------------------------------------------------------------------------

void BackupSettings::backUpNow(bool first)
{
    if (!m_config.ready || m_status.value(QStringLiteral("running")).toBool()) return;
    clearError();
    // Shown as starting until the backup writes its status (or a little while, if it never does)
    m_startingUntil = QDateTime::currentDateTimeUtc().addSecs(20);
    readStatus();
    QTimer::singleShot(21000, this, &BackupSettings::readStatus);

    const QString exe = program();
    const QString run = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
    if (run.isEmpty()) {
        QProcess::startDetached(exe, QStringList{QStringLiteral("run"), QStringLiteral("--now")} + (first ? QStringList{QStringLiteral("--first")} : QStringList{}));
        return;
    }
    // A unit of its own, like the timer's backup: it goes on if the Control
    // Panel closes, it's in the journal, and Stop stops it cleanly
    QStringList args{QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"),
                           QStringLiteral("--unit=zirah-backup-now"), QStringLiteral("--slice=background.slice"), QStringLiteral("--nice=10"),
                           QStringLiteral("--property=IOSchedulingClass=idle"), QStringLiteral("--property=KillMode=mixed"),
                           QStringLiteral("--property=KillSignal=SIGINT"), QStringLiteral("--property=TimeoutStopSec=90"),
                           QStringLiteral("--property=UMask=0077"), QStringLiteral("--"), exe, QStringLiteral("run"), QStringLiteral("--now")};
    if (first) args << QStringLiteral("--first");
    spawn(run, args, [exe, first](int code, const QByteArray &, const QByteArray &err) {
        if (code == 0) return;
        // Still there from a moment ago: that one is running
        if (err.contains("already exists") || err.contains("already loaded")) return;
        QProcess::startDetached(exe, QStringList{QStringLiteral("run"), QStringLiteral("--now")} + (first ? QStringList{QStringLiteral("--first")} : QStringList{}));
    });
}

void BackupSettings::stop()
{
    m_startingUntil = {};
    // zirah-backup passes it on to restic, which takes its lock off the backup and stops
    const qint64 pid = fb::readStatus().value(QLatin1String("pid")).toInteger();
    if (isBackupProcess(pid)) ::kill(pid_t(pid), SIGINT);
    readStatus();
}

void BackupSettings::unlock()
{
    if (!m_busy.isEmpty()) return;
    setBusy(QStringLiteral("unlock"));
    // Only locks whose process is gone are removed: a backup in use stays locked
    tool({QStringLiteral("restic"), QStringLiteral("unlock")}, [this](int code, const QByteArray &, const QByteArray &err) {
        setBusy({});
        if (code != 0) {
            const fb::Problem p = problem(code, err);
            setError(p.words, p.kind);
            return;
        }
        clearError();
        emit message(tr("Unlocked. Backing up now."));
        backUpNow();
    });
}

void BackupSettings::revealPassword()
{
    if (!m_busy.isEmpty() || m_config.repoId.isEmpty()) return;
    clearError();
    setBusy(QStringLiteral("password"));
    using Answer = QPair<QByteArray, QString>;
    auto *watcher = new QFutureWatcher<Answer>(this);
    connect(watcher, &QFutureWatcher<Answer>::finished, this, [this, watcher] {
        Answer answer = watcher->result();
        watcher->deleteLater();
        setBusy({});
        if (answer.first.isEmpty()) {
            setError(answer.second.isEmpty() ? tr("The keyring didn’t give the password.") : answer.second, QStringLiteral("password-missing"));
            return;
        }
        emit passwordShown(QString::fromUtf8(answer.first), false);
        fb::wipe(answer.first);
    });
    // The keyring may ask the person first (it was saved by zirah-backup): not on the window's thread
    const QString id = m_config.repoId;
    watcher->setFuture(QtConcurrent::run([id] {
        QString why;
        QByteArray password = fb::readPassword(id, &why);
        return Answer(password, why);
    }));
}

QString BackupSettings::bytes(double n) const
{
    const QLocale locale;
    if (n < 1000) return tr("%1 bytes").arg(locale.toString(qint64(std::max(0.0, n))));
    static const char *const units[] = {"KB", "MB", "GB", "TB", "PB"};
    int u = -1;
    while (n >= 1000 && u < 4) {
        n /= 1000;
        ++u;
    }
    // "1.4 MB", "640 GB": one decimal under ten, none above
    QString number = locale.toString(n, 'f', n < 9.95 ? 1 : 0);
    const QString zero = locale.decimalPoint() + locale.zeroDigit();
    if (number.endsWith(zero)) number.chop(zero.size());
    return number + u' ' + QLatin1String(units[u]);
}

// ---- Restore a file ---------------------------------------------------------------------------------------------

QString BackupSettings::rootOf(const QString &snapshot) const
{
    for (const QVariant &v : m_snapshots) {
        const QVariantMap s = v.toMap();
        if (s.value(QStringLiteral("id")).toString() == snapshot) return s.value(QStringLiteral("root")).toString();
    }
    return QDir::homePath();
}

QDateTime BackupSettings::timeOf(const QString &snapshot) const
{
    for (const QVariant &v : m_snapshots) {
        const QVariantMap s = v.toMap();
        if (s.value(QStringLiteral("id")).toString() == snapshot)
            return QDateTime::fromMSecsSinceEpoch(qint64(s.value(QStringLiteral("time")).toDouble()));
    }
    return {};
}

QVariantList BackupSettings::withToday(QVariantList list, const QString &root) const
{
    // Today's copy of each: there, and whether it's like the one in the backup
    for (QVariant &v : list) {
        QVariantMap e = v.toMap();
        const QString today = todayPath(e.value(QStringLiteral("path")).toString(), root);
        const QFileInfo fi(today);
        const bool exists = fi.exists() || fi.isSymLink();
        bool differs = false;
        if (exists && e.value(QStringLiteral("type")).toString() == QLatin1String("file")) {
            const qint64 then = qint64(e.value(QStringLiteral("mtime")).toDouble()) / 1000;
            const qint64 now = fi.lastModified().toSecsSinceEpoch();
            differs = fi.size() != qint64(e.value(QStringLiteral("size")).toDouble()) || qAbs(then - now) > 1;
        }
        e.insert(QStringLiteral("todayPath"), today);
        e.insert(QStringLiteral("today"), exists);
        e.insert(QStringLiteral("todayMtime"), exists ? double(fi.lastModified().toMSecsSinceEpoch()) : 0.0);
        e.insert(QStringLiteral("differs"), differs);
        e.insert(QStringLiteral("gone"), !exists);
        v = e;
    }
    return list;
}

void BackupSettings::browse(const QString &snapshot, const QString &rel)
{
    if (snapshot.isEmpty()) return;
    QString clean = QDir::cleanPath(rel);
    while (clean.startsWith(u'/')) clean.remove(0, 1);
    if (clean == QLatin1String(".") || clean.startsWith(QLatin1String(".."))) clean.clear();
    const QString root = rootOf(snapshot);
    const QString path = clean.isEmpty() ? root : root + u'/' + clean;
    const QString key = snapshot + u'\n' + path;
    // Asked again while it's being listed: that listing answers
    if (m_listing && m_listProc && key == m_listKey) return;
    m_browseSnapshot = snapshot;
    m_browseRel = clean;
    m_browseError.clear();
    cancel(m_listProc);
    const quint64 gen = ++m_listGen;
    m_listKey = key;
    if (m_listCache.contains(key)) {
        m_entries = withToday(m_listCache.value(key), root);
        m_listing = false;
        emit browseChanged();
        return;
    }
    m_entries.clear();
    m_listing = true;
    emit browseChanged();
    m_listProc = tool({QStringLiteral("restic"), QStringLiteral("ls"), QStringLiteral("--json"), snapshot, path},
                      [this, gen, key, path, root](int code, const QByteArray &out, const QByteArray &err) {
        if (gen != m_listGen) return;
        m_listing = false;
        if (code != 0) {
            m_browseError = problem(code, err).words;
            emit browseChanged();
            return;
        }
        // restic lists the folder itself too (and, in some versions, the folders on the way): only its contents
        bool seen = path == root;
        QVariantList nodes;
        for (const QByteArray &line : out.split('\n')) {
            const QJsonObject o = QJsonDocument::fromJson(line).object();
            if (o.value(QLatin1String("struct_type")).toString() != QLatin1String("node")
                && o.value(QLatin1String("message_type")).toString() != QLatin1String("node"))
                continue;
            const QString p = o.value(QLatin1String("path")).toString();
            if (p == path) seen = true;
            else if (parentOf(p) == path) nodes << nodeEntry(o, root);
        }
        if (nodes.isEmpty() && !seen) m_browseError = tr("This folder isn’t in that backup.");
        sortEntries(nodes);
        m_listCache.insert(key, nodes);
        m_listOrder.removeAll(key);
        m_listOrder.append(key);
        while (m_listOrder.size() > kListCache) m_listCache.remove(m_listOrder.takeFirst());
        m_entries = withToday(nodes, root);
        emit browseChanged();
    });
}

void BackupSettings::find(const QString &snapshot, const QString &text)
{
    const QString words = text.trimmed();
    cancel(m_findProc);
    const quint64 gen = ++m_findGen;
    if (words.isEmpty() || snapshot.isEmpty()) {
        clearFind();
        return;
    }
    m_findText = words;
    m_found.clear();
    m_findError.clear();
    m_foundMore = false;
    m_finding = true;
    emit findChanged();
    const QString root = rootOf(snapshot);
    // restic matches names with wildcards: anything with these letters in its name
    const QString pattern = u'*' + fb::literalPattern(words) + u'*';
    m_findProc = tool({QStringLiteral("restic"), QStringLiteral("find"), QStringLiteral("--json"), QStringLiteral("--ignore-case"),
                       QStringLiteral("--snapshot"), snapshot, pattern},
                      [this, gen, root](int code, const QByteArray &out, const QByteArray &err) {
        if (gen != m_findGen) return;
        m_finding = false;
        if (code != 0) {
            m_findError = problem(code, err).words;
            emit findChanged();
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(out);
        const QJsonArray groups = doc.isArray() ? doc.array() : QJsonArray{doc.object()};
        QVariantList hits;
        int total = 0;
        for (const QJsonValue &g : groups) {
            for (const QJsonValue &match : g.toObject().value(QLatin1String("matches")).toArray()) {
                ++total;
                if (hits.size() < kMaxFound) hits << nodeEntry(match.toObject(), root);
            }
        }
        m_foundMore = total > hits.size();
        m_found = withToday(hits, root);
        emit findChanged();
    });
}

void BackupSettings::clearFind()
{
    cancel(m_findProc);
    ++m_findGen;
    m_findText.clear();
    m_found.clear();
    m_findError.clear();
    m_finding = false;
    m_foundMore = false;
    emit findChanged();
}

QTemporaryDir *BackupSettings::scratch()
{
    // Previews of private files: a folder only this person can read, gone when the Control Panel closes
    if (!m_scratch) m_scratch = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/zirah-backup-preview-XXXXXX"));
    return m_scratch->isValid() ? m_scratch.get() : nullptr;
}

void BackupSettings::showPreview(const QString &snapshot, const QVariantMap &entry)
{
    cancel(m_previewProc);
    const quint64 gen = ++m_previewGen;
    const QString kind = entry.value(QStringLiteral("kind")).toString();
    const double size = entry.value(QStringLiteral("size")).toDouble();
    m_preview = {{QStringLiteral("snapshot"), snapshot},
                 {QStringLiteral("rel"), entry.value(QStringLiteral("rel")).toString()},
                 {QStringLiteral("kind"), kind},
                 {QStringLiteral("loading"), false}};
    static const QString pdftoppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
    const bool file = entry.value(QStringLiteral("type")).toString() == QLatin1String("file");
    // Pictures, the start of a text, a PDF's first page (with poppler's pdftoppm); not huge ones
    const bool worth = file && ((kind == QLatin1String("image") && size <= 40e6) || (kind == QLatin1String("text") && size <= 512 * 1024)
                                || (kind == QLatin1String("pdf") && size <= 100e6 && !pdftoppm.isEmpty()));
    QTemporaryDir *dir = worth ? scratch() : nullptr;
    if (!dir) {
        emit previewChanged();
        return;
    }
    // Only the newest preview is kept
    for (const QString &old : QDir(dir->path()).entryList(QDir::Files)) QFile::remove(dir->filePath(old));
    const QString suffix = QFileInfo(entry.value(QStringLiteral("name")).toString()).suffix();
    const QString target = dir->filePath(QString::number(gen) + u'.' + (suffix.isEmpty() ? QStringLiteral("bin") : suffix));
    m_preview.insert(QStringLiteral("loading"), true);
    emit previewChanged();
    m_previewProc = tool({QStringLiteral("restic"), QStringLiteral("dump"), snapshot, entry.value(QStringLiteral("path")).toString()},
                         [this, gen, kind, target](int code, const QByteArray &, const QByteArray &err) {
        if (gen != m_previewGen) return;
        if (code != 0) {
            m_preview.insert(QStringLiteral("loading"), false);
            m_preview.insert(QStringLiteral("error"), problem(code, err).words);
            emit previewChanged();
            return;
        }
        if (kind == QLatin1String("pdf")) {
            const QString page = target + QStringLiteral("-page");
            m_previewProc = spawn(pdftoppm, {QStringLiteral("-png"), QStringLiteral("-singlefile"), QStringLiteral("-f"), QStringLiteral("1"),
                                             QStringLiteral("-l"), QStringLiteral("1"), QStringLiteral("-scale-to"), QStringLiteral("360"), target, page},
                                  [this, gen, page](int code, const QByteArray &, const QByteArray &) {
                if (gen != m_previewGen) return;
                m_preview.insert(QStringLiteral("loading"), false);
                const QString png = page + QStringLiteral(".png");
                if (code == 0 && QFileInfo::exists(png)) m_preview.insert(QStringLiteral("source"), QUrl::fromLocalFile(png).toString());
                emit previewChanged();
            });
            return;
        }
        m_preview.insert(QStringLiteral("loading"), false);
        if (kind == QLatin1String("text")) {
            QFile f(target);
            const QByteArray head = f.open(QIODevice::ReadOnly) ? f.read(4096) : QByteArray();
            if (!head.contains('\0')) m_preview.insert(QStringLiteral("text"), QString::fromUtf8(head));
        } else {
            m_preview.insert(QStringLiteral("source"), QUrl::fromLocalFile(target).toString());
        }
        emit previewChanged();
    }, target);
}

void BackupSettings::clearPreview()
{
    cancel(m_previewProc);
    ++m_previewGen;
    m_preview.clear();
    emit previewChanged();
}

void BackupSettings::openVersion(const QString &snapshot, const QVariantMap &entry)
{
    if (entry.value(QStringLiteral("type")).toString() != QLatin1String("file")) return;
    const QString path = entry.value(QStringLiteral("path")).toString();
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    base += QStringLiteral("/zirah-backup-open");
    // A folder per backup and file, so the copy keeps its own name (the app shows it)
    const QString dir = base + u'/' + snapshot.left(8) + u'-' + QString::number(qHash(path), 16);
    if (!QDir().mkpath(dir)) {
        emit message(tr("There’s no room to open it."));
        return;
    }
    QFile::setPermissions(base, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString file = dir + u'/' + entry.value(QStringLiteral("name")).toString();
    auto open = [this](const QString &f) {
        const QString why = zirah::openDocument(f);
        if (!why.isEmpty()) emit message(why);
    };
    if (QFileInfo::exists(file)) {
        open(file);
        return;
    }
    const QString part = file + QStringLiteral(".part");
    tool({QStringLiteral("restic"), QStringLiteral("dump"), snapshot, path}, [this, part, file, entry, open](int code, const QByteArray &, const QByteArray &err) {
        if (code != 0) {
            QFile::remove(part);
            emit message(problem(code, err).words);
            return;
        }
        QFile::rename(part, file);
        keepFacts(file, entry);
        // Read-only: changes to an old version would go nowhere, so the app says it can't save there
        QFile::setPermissions(file, QFileDevice::ReadOwner);
        open(file);
    }, part);
}

QVariantList BackupSettings::restoreFolders() const
{
    QVariantList out;
    const QString home = QDir::homePath();
    auto add = [&out](const QString &path, const QString &label) {
        if (path.isEmpty() || !QFileInfo(path).isDir()) return;
        for (const QVariant &v : out)
            if (v.toMap().value(QStringLiteral("value")).toString() == path) return;
        out << QVariantMap{{QStringLiteral("value"), path}, {QStringLiteral("label"), label}, {QStringLiteral("sub"), path}};
    };
    add(home, tr("Home"));
    for (const auto where : {QStandardPaths::DesktopLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DownloadLocation,
                             QStandardPaths::PicturesLocation, QStandardPaths::MusicLocation, QStandardPaths::MoviesLocation}) {
        const QString p = QStandardPaths::writableLocation(where);
        if (p != home) add(p, QFileInfo(p).fileName());
    }
    for (const fb::Drive &d : fb::removableDrives())
        if (!d.readOnly) add(d.mount, tr("The drive “%1”").arg(d.label));
    return out;
}

QString BackupSettings::dateTag(const QString &snapshot) const
{
    const QDateTime t = timeOf(snapshot);
    return t.isValid() ? QLocale().toString(t.toLocalTime().date(), QStringLiteral("d MMM")) : QString();
}

QString BackupSettings::restoredName(const QString &snapshot, const QVariantMap &entry) const
{
    const QString dir = QFileInfo(todayPath(entry.value(QStringLiteral("path")).toString(), rootOf(snapshot))).absolutePath();
    const QDateTime t = timeOf(snapshot);
    return freeName(dir, entry.value(QStringLiteral("name")).toString(), entry.value(QStringLiteral("type")).toString() != QLatin1String("file"),
                    dateTag(snapshot), t.isValid() ? t.toLocalTime().toString(QStringLiteral("HH.mm")) : QString());
}

QVariantMap BackupSettings::restoring() const
{
    if (!m_job) return {{QStringLiteral("active"), false}};
    return {{QStringLiteral("active"), true},
            {QStringLiteral("done"), m_job->index},
            {QStringLiteral("total"), int(m_job->items.size())},
            {QStringLiteral("current"), m_job->items.value(m_job->index).toMap().value(QStringLiteral("name")).toString()}};
}

void BackupSettings::restore(const QString &snapshot, const QVariantList &entries, const QString &folder)
{
    if (m_job || entries.isEmpty() || snapshot.isEmpty()) return;
    const QDateTime t = timeOf(snapshot);
    m_job = std::make_unique<RestoreJob>();
    m_job->snapshot = snapshot;
    m_job->root = rootOf(snapshot);
    m_job->folder = folder;
    m_job->items = entries;
    m_job->tag = dateTag(snapshot);
    // Colons can't be in names on most drives
    m_job->tagTime = t.isValid() ? t.toLocalTime().toString(QStringLiteral("HH.mm")) : QString();
    restoreNext();
}

void BackupSettings::restoreNext()
{
    if (!m_job) return;
    RestoreJob &job = *m_job;
    emit restoreChanged();
    if (job.index >= job.items.size()) {
        finishRestore();
        return;
    }
    const QVariantMap e = job.items.at(job.index).toMap();
    const QString path = e.value(QStringLiteral("path")).toString();
    const QString name = e.value(QStringLiteral("name")).toString();
    const bool file = e.value(QStringLiteral("type")).toString() == QLatin1String("file");
    // In place: beside today's copy. Its folder may be gone today: it's made again.
    const QString dest = job.folder.isEmpty() ? QFileInfo(todayPath(path, job.root)).absolutePath() : job.folder;
    auto next = [this] {
        if (!m_job) return;
        m_job->part.clear();
        ++m_job->index;
        restoreNext();
    };
    if (!QDir().mkpath(dest)) {
        job.failed << tr("“%1”: its folder couldn’t be made.").arg(name);
        next();
        return;
    }
    const QString finalName = freeName(dest, name, !file, job.tag, job.tagTime);

    if (file) {
        // Into a hidden file first: a half-written file never shows under the real name
        job.part = dest + QStringLiteral("/.") + finalName + QStringLiteral(".restoring");
        const QString part = job.part;
        tool({QStringLiteral("restic"), QStringLiteral("dump"), job.snapshot, path},
             [this, e, part, dest, finalName, name, next](int code, const QByteArray &, const QByteArray &err) {
            if (!m_job) {
                QFile::remove(part);
                return;
            }
            if (code == 0) {
                keepFacts(part, e);
                // Something may have taken the name meanwhile: rename never overwrites
                QString target = dest + u'/' + finalName;
                if (taken(target)) target = dest + u'/' + freeName(dest, finalName, false, m_job->tag, m_job->tagTime);
                if (QFile::rename(part, target)) m_job->done << target;
                else {
                    QFile::remove(part);
                    m_job->failed << tr("“%1” couldn’t be put in its folder.").arg(name);
                }
            } else {
                QFile::remove(part);
                m_job->failed << QStringLiteral("“%1”: %2").arg(name, problem(code, err).words);
            }
            next();
        }, part);
        return;
    }

    // A folder (or a link): restic restores it under a hidden folder beside where it goes, then it's moved into place
    auto staging = std::make_shared<QTemporaryDir>(dest + QStringLiteral("/.zirah-restore-XXXXXX"));
    if (!staging->isValid()) {
        job.failed << tr("“%1”: there’s no room to restore it.").arg(name);
        next();
        return;
    }
    tool({QStringLiteral("restic"), QStringLiteral("restore"), job.snapshot, QStringLiteral("--target"), staging->path(),
          QStringLiteral("--include"), fb::literalPattern(path)},
         [this, staging, path, dest, finalName, name, next](int code, const QByteArray &, const QByteArray &err) {
        if (!m_job) return;
        // restic makes the whole path again under the target
        const QString got = staging->path() + path;
        const QString target = dest + u'/' + finalName;
        if (code != 0) m_job->failed << QStringLiteral("“%1”: %2").arg(name, problem(code, err).words);
        else if (!taken(got)) m_job->failed << tr("“%1” wasn’t in that backup.").arg(name);
        else if (taken(target) || !QDir().rename(got, target)) m_job->failed << tr("“%1” couldn’t be put in its folder.").arg(name);
        else m_job->done << target;
        next();
        // (the staging folder, with anything left in it, goes when the last copy of `staging` does)
    });
}

void BackupSettings::finishRestore()
{
    const std::unique_ptr<RestoreJob> job = std::move(m_job);
    emit restoreChanged();
    const int ok = int(job->done.size());
    const int total = int(job->items.size());
    QString words;
    if (ok == total && ok == 1) {
        const QFileInfo fi(job->done.first());
        words = tr("“%1” is back, in %2.").arg(fi.fileName(), folderWords(fi.absolutePath()));
    } else if (ok == total) {
        words = job->folder.isEmpty() ? tr("%n are back, each beside today’s.", nullptr, ok)
                                      : tr("%n are back, in %1.", nullptr, ok).arg(folderWords(job->folder));
    } else if (ok == 0) {
        words = job->failed.isEmpty() ? tr("Nothing came back.") : job->failed.first();
    } else {
        words = tr("%1 of %2 are back. %3").arg(ok).arg(total).arg(job->failed.value(0));
    }
    const QString folder = ok > 0 ? QFileInfo(job->done.first()).absolutePath() : QString();
    emit restored(ok == total, words, folder);
}

void BackupSettings::endBrowsing()
{
    cancel(m_listProc);
    cancel(m_findProc);
    cancel(m_previewProc);
    ++m_listGen;
    ++m_findGen;
    ++m_previewGen;
    m_listing = false;
    m_finding = false;
    m_findText.clear();
    m_found.clear();
    m_findError.clear();
    m_preview.clear();
    emit browseChanged();
    emit findChanged();
    emit previewChanged();
}
