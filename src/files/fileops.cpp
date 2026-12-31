#include "fileops.h"
#include "netmounts.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include "opener.h"
#include "folder.h"
#include "packagekind.h"
#include "archives.h"
#include "origin.h"
#include "recent.h"
#include <QClipboard>
#include <QDir>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMetaMethod>
#include <QMimeData>
#include <QMimeDatabase>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>
#include <functional>
#include <unistd.h>

namespace
{
const char *kGnomeCopied = "x-special/gnome-copied-files";

QString trashRoot()
{
    return QFileInfo(FolderModel::trashFilesPath()).path();
}

/** Inside @root (after resolving links), and not @root itself? */
bool isInside(const QString &path, const QString &root)
{
    const QString p = QFileInfo(path).absoluteFilePath();
    const QString r = QDir::cleanPath(root) + "/";
    return p.startsWith(r);
}

QString display(const QString &path)
{
    return QFileInfo(path).fileName();
}

/** "name", or "name 2", "name 3"… so nothing is overwritten. */
QString uniqueIn(const QString &dir, const QString &name, const QString &firstSuffix = QString())
{
    QDir d(dir);
    const QFileInfo info(name);
    const QString base = info.completeBaseName().isEmpty() ? name : info.completeBaseName();
    const QString ext = info.completeBaseName().isEmpty() || info.suffix().isEmpty() ? QString() : "." + info.suffix();
    QString candidate = firstSuffix.isEmpty() ? name : base + firstSuffix + ext;
    for (int i = 2; d.exists(candidate); ++i)
        candidate = base + (firstSuffix.isEmpty() ? QString() : firstSuffix) + " " + QString::number(i) + ext;
    return candidate;
}

bool copyRecursive(const QString &src, const QString &dst)
{
    const QFileInfo info(src);
    if (info.isSymLink()) return QFile::link(info.symLinkTarget(), dst);
    if (!info.isDir()) {
        const bool ok = QFile::copy(src, dst);
        if (ok) origin::Marks::of(src, true).put(dst);
        return ok;
    }
    if (!QDir().mkpath(dst)) return false;
    const QDir dir(src);
    for (const QFileInfo &e : dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        if (!copyRecursive(e.absoluteFilePath(), dst + "/" + e.fileName())) return false;
    }
    QFile::setPermissions(dst, QFile::permissions(src));
    return true;
}

bool removeAny(const QString &path)
{
    const QFileInfo info(path);
    if (info.isDir() && !info.isSymLink()) return QDir(path).removeRecursively();
    return QFile::remove(path);
}
}

FileOps::FileOps(QObject *parent) : QObject(parent)
{
    m_encrypted = rootIsEncrypted();
    // Computers working here with Zirah Remote (Send to): the shell says when they come and go
    QDBusConnection::sessionBus().connect(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/Remote"), QStringLiteral("org.zirah.Shell.Remote"),
                                          QStringLiteral("ComputersChanged"), this, SLOT(readRemoteComputers()));
    readRemoteComputers();
    // Zirah for Mac: the Mac's shared folders, which the Mac app can change any time
    if (QFileInfo::exists(QStringLiteral("/run/zirah-mac"))) {
        m_onMac = true;
        m_macWatch.addPath(QStringLiteral("/run/zirah-mac"));
        connect(&m_macWatch, &QFileSystemWatcher::directoryChanged, this, &FileOps::readMac);
        readMac();
    }
    // The Trash folders, so the Trash place always opens (freedesktop.org spec)
    QDir().mkpath(trashRoot() + "/files");
    QDir().mkpath(trashRoot() + "/info");
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &FileOps::clipboardChanged);
    connect(&m_job, &QFutureWatcher<JobResult>::finished, this, [this] {
        const JobResult result = m_job.result();
        m_jobTimer.stop();
        m_busy = false;
        m_jobInfo = {};
        m_jobFlying.clear();
        m_jobState.reset();
        const auto after = m_jobAfter;
        m_jobAfter = {};
        emit jobChanged();
        emit busyChanged();
        emit trashChanged();
        if (after) after(result);
        if (!m_waiting) emit done(result.message.isEmpty() ? m_jobDone : result.message);   // (else it only asked)
        startNext();
    });
    m_jobTimer.setInterval(250);
    connect(&m_jobTimer, &QTimer::timeout, this, &FileOps::updateJob);
    // Free space changes, and drives come and go under /media/NAME: the
    // mounts looked at again every few seconds, as the desktop does (this
    // asks nobody; udisks2 is only asked when it says something changed)
    watchPins();
    m_drivePoll.setInterval(3000);
    connect(&m_drivePoll, &QTimer::timeout, this, &FileOps::rebuildDrives);
    m_drivePoll.start();
    // ...and hear at once from udisks2 when a drive or a file system comes
    // or goes (drives that aren't open, fileops-drives.cpp)
    m_udSoon.setSingleShot(true);
    m_udSoon.setInterval(300);
    connect(&m_udSoon, &QTimer::timeout, this, &FileOps::refreshUdisks);
    QDBusConnection bus = QDBusConnection::systemBus();
    for (const char *signal : {"InterfacesAdded", "InterfacesRemoved"})
        bus.connect("org.freedesktop.UDisks2", "/org/freedesktop/UDisks2", "org.freedesktop.DBus.ObjectManager",
                    signal, this, SLOT(udisksChanged()));
    // ...or when one is opened, closed, unlocked, relabelled or its media
    // changes (its properties; not jobs' progress or SMART readings)
    for (const char *iface : {"org.freedesktop.UDisks2.Filesystem", "org.freedesktop.UDisks2.Block",
                              "org.freedesktop.UDisks2.Encrypted", "org.freedesktop.UDisks2.Drive"})
        bus.connect("org.freedesktop.UDisks2", QString(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
                    QStringList{QString::fromLatin1(iface)}, QString(), this, SLOT(udisksChanged()));
    // ...and everything again when udisks2 (re)starts
    auto *udisks = new QDBusServiceWatcher("org.freedesktop.UDisks2", bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(udisks, &QDBusServiceWatcher::serviceRegistered, this, &FileOps::udisksChanged);
    pollDrives();
}

QString FileOps::sizeText(double bytes) const
{
    return FolderModel::sizeText(qint64(bytes));
}

QString FileOps::busyText() const
{
    if (!m_busy) return {};
    const int percent = qRound(m_jobInfo.value("fraction").toDouble() * 100);
    return QStringLiteral("%1 %2 %").arg(m_jobInfo.value("verb").toString()).arg(percent);
}

// ---- the long job and its panel ----

void FileOps::runJob(const QString &kind, const QString &title, const QString &doneText, std::function<JobResult(JobState *)> work,
                     std::function<void(const JobResult &)> after)
{
    if (m_busy) return;
    m_busy = true;
    m_jobKind = kind;
    m_jobTitle = title;
    m_jobDone = doneText;
    m_jobAfter = after;
    m_jobState = std::make_shared<JobState>();
    m_jobSamples.clear();
    m_jobClock.start();
    auto state = m_jobState;
    m_job.setFuture(QtConcurrent::run([work, state] { return work(state.get()); }));
    m_jobTimer.start();
    updateJob();
    emit busyChanged();
}

void FileOps::updateJob()
{
    if (!m_jobState) return;
    JobState *s = m_jobState.get();
    const qint64 ms = m_jobClock.elapsed(), done = s->done, total = s->total;
    const int itemsDone = s->itemsDone, itemsTotal = s->itemsTotal;
    // The speed over the last few seconds (not counting a pause)
    if (!s->paused) m_jobSamples.append({ms, done});
    while (m_jobSamples.size() > 2 && m_jobSamples.first().first < ms - 4000) m_jobSamples.removeFirst();
    double speed = 0;
    if (m_jobSamples.size() >= 2) {
        const auto &a = m_jobSamples.first(), &b = m_jobSamples.last();
        if (b.first > a.first) speed = double(b.second - a.second) * 1000.0 / double(b.first - a.first);
    }
    const double fraction = total > 0 ? double(done) / double(total) : (itemsTotal > 0 ? double(itemsDone) / itemsTotal : 0.0);
    QString left;
    if (speed > 0 && total > done && ms > 2000 && !s->paused) {
        const qint64 secs = qint64((total - done) / speed);
        left = secs < 5 ? tr("Almost done") : secs < 60 ? tr("About %1 seconds left").arg((secs + 4) / 5 * 5)
             : secs < 90 ? tr("About a minute left")
             : secs < 3600 ? tr("About %1 minutes left").arg((secs + 30) / 60)
             : secs < 5400 ? tr("About an hour left") : tr("About %1 hours left").arg((secs + 1800) / 3600);
    }
    QString amount = total > 0 ? tr("%1 of %2").arg(FolderModel::sizeText(done), FolderModel::sizeText(total))
                               : tr("%1 of %2 items").arg(itemsDone).arg(itemsTotal);
    const QString verb = m_jobKind == "move" ? tr("Moving") : m_jobKind == "extract" ? tr("Unpacking")
                       : m_jobKind == "compress" ? tr("Zipping") : m_jobKind == "undo" ? tr("Moving back") : m_jobKind == "delete" ? tr("Deleting") : tr("Copying");
    m_jobInfo = {{"active", true}, {"kind", m_jobKind}, {"title", m_jobTitle}, {"verb", verb},
                 {"fraction", std::min(1.0, fraction)}, {"amount", amount},
                 {"speed", speed > 0 && !s->paused && !s->finishing ? tr("%1/s").arg(FolderModel::sizeText(qint64(speed))) : QString()},
                 {"left", left}, {"current", s->currentName()}, {"paused", bool(s->paused)},
                 {"counting", bool(s->counting)}, {"finishing", bool(s->finishing)}, {"seconds", double(ms) / 1000.0},
                 {"items", itemsTotal > 1 ? tr("%1 of %2").arg(std::min(itemsDone + 1, itemsTotal)).arg(itemsTotal) : QString()}, {"flying", m_jobFlying}};
    emit jobChanged();
}

void FileOps::pauseJob(bool pause)
{
    if (!m_jobState) return;
    m_jobState->paused = pause;
    m_jobSamples.clear();
    updateJob();
}

void FileOps::stopJob()
{
    if (!m_jobState) return;
    m_jobState->cancel = true;
    m_jobState->paused = false;
}

// ---- zip, tar, rar ----

bool FileOps::isArchive(const QString &path) const
{
    return archives::isArchive(path);
}

bool FileOps::unpacksOnOpen(const QString &path) const
{
    return archives::unpacksOnOpen(path);
}

QString FileOps::unpack(const QString &path)
{
    if (m_busy) return tr("Wait for the last job to finish, then try again.");
    if (!archives::isArchive(path)) return tr("Files can’t unpack “%1”.").arg(display(path));
    if (!QFileInfo(QFileInfo(path).absolutePath()).isWritable())
        return tr("“%1” can’t be unpacked here: nothing can be put in this folder.").arg(display(path));
    runJob("extract", tr("Unpacking “%1”").arg(display(path)), QString(),
           [path](JobState *s) { return archives::extract(path, s); },
           [this](const JobResult &r) {
               if (r.made.isEmpty()) return;
               if (!hasNoTrash(r.made.first())) pushUndo({"copy", tr("Undo Unpack"), {}, r.made});
               emit reveal(r.made.first());
           });
    return {};
}

QString FileOps::compress(const QStringList &paths)
{
    if (m_busy) return tr("Wait for the last job to finish, then try again.");
    if (paths.isEmpty()) return {};
    const QString dir = QFileInfo(paths.first()).absolutePath();
    if (!QFileInfo(dir).isWritable()) return tr("A zip can’t be made here: nothing can be put in this folder.");
    // "report.zip" for one file, "Photos.zip" for a folder, "Archive.zip" for several
    QString name = tr("Archive");
    if (paths.size() == 1) {
        const QFileInfo one(paths.first());
        name = one.isDir() || one.completeBaseName().isEmpty() ? one.fileName() : one.completeBaseName();
    }
    const QString zip = dir + "/" + jobs::uniqueIn(dir, name + ".zip");
    runJob("compress", tr("Zipping %1").arg(paths.size() == 1 ? "“" + display(paths.first()) + "”" : tr("%1 items").arg(paths.size())), QString(),
           [paths, zip](JobState *s) { return archives::compress(paths, zip, s); },
           [this](const JobResult &r) {
               if (r.made.isEmpty()) return;
               if (!hasNoTrash(r.made.first())) pushUndo({"copy", tr("Undo Zip"), {}, r.made});
               emit reveal(r.made.first());
           });
    return {};
}

// ---- Undo ----

void FileOps::pushUndo(const UndoStep &step)
{
    m_undo.append(step);
    while (m_undo.size() > 20) m_undo.removeFirst();
    ++m_undoSerial;
    emit undoChanged();
}

QString FileOps::undo()
{
    if (m_busy) return tr("Wait for the copy to finish, then try again.");
    if (m_undo.isEmpty()) return tr("There’s nothing to undo.");
    const UndoStep step = m_undo.takeLast();
    emit undoChanged();
    return undoStep(step);
}

/** What a copy or move replaced, back from the Trash once its place is free again; what to add to the message */
QString FileOps::putBackReplaced(const UndoStep &step)
{
    QStringList inTrash;
    for (const auto &p : step.replaced) if (QFileInfo::exists(p.first) || QFileInfo(p.first).isSymLink()) inTrash << p.first;
    QString said;
    if (!inTrash.isEmpty()) {
        const QString why = restore(inTrash);
        said = why.isEmpty() ? tr("What they replaced is back.") : why;
    }
    if (step.lost || inTrash.size() < step.replaced.size()) said += (said.isEmpty() ? "" : " ") + tr("Some of what was replaced can’t be brought back.");
    return said.isEmpty() ? said : " " + said;
}

QString FileOps::undoStep(const UndoStep &step)
{
    if (step.kind == "rename") {
        // Every name back, in two steps (some may have swapped)
        QList<QPair<QString, QString>> live;
        QSet<QString> leaving;
        for (const auto &p : step.pairs)
            if (QFileInfo::exists(p.first) || QFileInfo(p.first).isSymLink()) { live << p; leaving.insert(p.first); }
        if (live.isEmpty()) return tr("It isn’t there any more.");
        for (const auto &p : std::as_const(live))
            if (QFileInfo::exists(p.second) && !leaving.contains(p.second))
                return tr("There is already something called “%1” there.").arg(display(p.second));
        QStringList passing;
        for (int i = 0; i < live.size(); ++i) {
            const QString tmp = QFileInfo(live.at(i).first).absolutePath() + "/.zirah-renaming-" + QString::number(i);
            passing << (QFile::rename(live.at(i).first, tmp) ? tmp : live.at(i).first);
        }
        int back = 0;
        for (int i = 0; i < live.size(); ++i) if (QFile::rename(passing.at(i), live.at(i).second)) ++back;
        return live.size() == 1 ? tr("It’s called “%1” again.").arg(display(live.first().second)) : tr("%1 names put back.").arg(back);
    }
    if (step.kind == "trash") {
        QStringList inTrash;
        for (const auto &p : step.pairs) if (QFileInfo::exists(p.first) || QFileInfo(p.first).isSymLink()) inTrash << p.first;
        if (inTrash.isEmpty()) return tr("It isn’t in the Trash any more.");
        const QString why = restore(inTrash);
        return why.isEmpty() ? (inTrash.size() == 1 ? tr("Put back from the Trash.") : tr("%1 items put back from the Trash.").arg(inTrash.size())) : why;
    }
    if (step.kind == "newfolder" || step.kind == "copy") {
        QStringList there;
        for (const QString &p : step.made) if (QFileInfo::exists(p)) there << p;
        if (there.isEmpty() && step.replaced.isEmpty()) return tr("It isn’t there any more.");
        if (there.isEmpty()) return putBackReplaced(step).trimmed();
        // An empty new folder just goes; anything else goes to the Trash, never gone for good
        if (step.kind == "newfolder" && there.size() == 1 && QDir(there.first()).isEmpty() && QDir().rmdir(there.first()))
            return tr("Removed “%1”.").arg(display(there.first()));
        // On a server there's no Trash: copies that are still like the ones here go
        if (step.kind == "copy" && hasNoTrash(there.first()) && !step.from.isEmpty()) {
            QList<QPair<QString, QString>> copies;
            for (const QString &p : std::as_const(there)) copies << qMakePair(p, step.from.value(p));
            m_jobFlying.clear();
            const QString rest = putBackReplaced(step);   // (what was replaced there is gone for good: it says so)
            runJob("delete", step.label, QString(), [copies, rest](JobState *s) {
                JobResult r = jobs::removeCopies(copies, s);
                r.message += rest;
                return r;
            }, {});
            return {};
        }
        if (hasNoTrash(there.first())) return tr("Changed since, so kept: %1.").arg(display(there.first()));
        const QString why = moveToTrashQuiet(there);
        return why.isEmpty() ? (step.kind == "copy" ? tr("The copies are in the Trash.") + putBackReplaced(step) : tr("“%1” is in the Trash.").arg(display(there.first()))) : why;
    }
    if (step.kind == "move") {
        // Back where they were: at once on the same disk, else as a job
        QList<QPair<QString, QString>> across;
        int back = 0;
        for (const auto &p : step.pairs) {
            if (!QFileInfo::exists(p.first) && !QFileInfo(p.first).isSymLink()) continue;
            const QString dir = QFileInfo(p.second).path();
            QDir().mkpath(dir);   // (a folder whose files all went into another one is gone)
            const QString to = dir + "/" + jobs::uniqueIn(dir, QFileInfo(p.second).fileName());
            if (jobs::sameDisk(p.first, dir) && origin::move(p.first, to)) ++back;
            else across << p;
        }
        if (!across.isEmpty()) {
            runJob("undo", across.size() == 1 ? tr("Moving “%1” back").arg(display(across.first().first)) : tr("Moving %1 items back").arg(across.size()),
                   QString(), [across](JobState *s) { return jobs::moveBack(across, s); },
                   [this, step](const JobResult &r) { if (!r.stopped) putBackReplaced(step); });
            return {};
        }
        emit trashChanged();
        return (back == 0 ? tr("They aren’t there any more.") : back == 1 ? tr("Moved back.") : tr("%1 items moved back.").arg(back)) + putBackReplaced(step);
    }
    return {};
}

bool FileOps::isDir(const QString &path) const
{
    return QFileInfo(path).isDir();
}

QVariantMap FileOps::volumeOf(const QString &path) const
{
    const QStorageInfo v(path);
    if (!v.isValid() || !v.isReady() || v.bytesTotal() <= 0) return {};
    // To the nearest 10 MB, so it doesn't flicker (and the sidebar and the status line agree)
    const qint64 total = v.bytesTotal(), free = qRound64(double(v.bytesAvailable()) / 1e7) * 10'000'000;
    return {{"total", double(total)}, {"free", double(free)}, {"freeText", FolderModel::sizeText(free)},
            {"totalText", FolderModel::sizeText(total)}, {"used", total > 0 ? double(total - v.bytesFree()) / double(total) : 0.0},
            {"name", v.displayName()}};
}

QString FileOps::homePath() const
{
    return QDir::homePath();
}

QString FileOps::trashPath() const
{
    return QDir::cleanPath(FolderModel::trashFilesPath());
}

QVariantList FileOps::places() const
{
    // Icons: Zirah's illustrated ones (fx, src/ui/FxIcon.qml) where there is
    // one, else the design's 24-unit line path on a tile tinted fg/bg
    // (IconTile); the line path is also the fallback when the pictures
    // aren't installed.
    struct Place { QString label; QStandardPaths::StandardLocation where; QString fx, icon, fg, bg; };
    const QList<Place> list{
        {tr("Home"), QStandardPaths::HomeLocation, "home", "M4 11l8-7l8 7v9H4z M10 20v-5h4v5", "#2563EB", "#DBEAFE"},
        {tr("Desktop"), QStandardPaths::DesktopLocation, "", "M3 5h18v11H3z M8 20h8 M12 16v4", "#0D9488", "#CCFBF1"},
        {tr("Documents"), QStandardPaths::DocumentsLocation, "documents", "M6 3h9l4 4v14H6z M14 3v5h5", "#2563EB", "#DBEAFE"},
        {tr("Downloads"), QStandardPaths::DownloadLocation, "downloads", "M12 4v11 M7 10l5 5l5-5 M5 20h14", "#2563EB", "#DBEAFE"},
        {tr("Pictures"), QStandardPaths::PicturesLocation, "pictures", "M5 4h14a1 1 0 0 1 1 1v14a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V5a1 1 0 0 1 1-1z M4 16l5-5l4 4l3-3l4 4", "#2563EB", "#DBEAFE"},
        {tr("Music"), QStandardPaths::MusicLocation, "", "M9 18V6l10-2v12 M6.5 15.5a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z M16.5 13.5a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z", "#DB2777", "#FCE7F3"},
        {tr("Videos"), QStandardPaths::MoviesLocation, "", "M4 6h11a1 1 0 0 1 1 1v10a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1z M16 10l5-3v10l-5-3", "#EA580C", "#FFEDD5"},
    };
    QVariantList out;
    // Applications first: not a folder but the installed apps; packages dropped on it install
    out.append(QVariantMap{{"label", tr("Applications")}, {"path", QString::fromLatin1(FolderModel::kAppsPath)}, {"fx", ""},
                           {"icon", "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z"}, {"fg", "#4F46E5"}, {"bg", "#E0E7FF"},
                           {"section", "places"}});
    for (const Place &p : list) {
        const QString path = QStandardPaths::writableLocation(p.where);
        // XDG folders that are just Home (not set up) are left out, and the Desktop unless it's there.
        if (path.isEmpty() || !QFileInfo(path).isDir()) continue;
        if (p.where != QStandardPaths::HomeLocation && QDir(path) == QDir::home()) continue;
        out.append(QVariantMap{{"label", p.label}, {"path", QDir::cleanPath(path)}, {"fx", p.fx}, {"icon", p.icon},
                               {"fg", p.fg}, {"bg", p.bg}, {"section", "places"}});
        // Recent, under Home: the files opened lately
        if (p.where == QStandardPaths::HomeLocation)
            out.append(QVariantMap{{"label", tr("Recent")}, {"path", QString::fromLatin1(FolderModel::kRecentPath)}, {"fx", ""},
                                   {"icon", "M12 7v5l3 2 M12 3a9 9 0 1 0 0.01 0z"}, {"fg", "#7C3AED"}, {"bg", "#EDE9FE"},
                                   {"section", "places"}});
    }
    out.append(QVariantMap{{"label", tr("Trash")}, {"path", trashPath()}, {"fx", "trash"},
                           {"icon", "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13 M10 11v6 M14 11v6"}, {"fg", "#475569"}, {"bg", "#E2E8F0"},
                           {"section", "other"}});
    out.append(QVariantMap{{"label", tr("Network")}, {"path", QString::fromLatin1(FolderModel::kNetworkPath)}, {"fx", ""},
                           {"icon", "M4 5h16v10H4z M8 19h8 M12 15v4"}, {"fg", "#0D9488"}, {"bg", "#CCFBF1"}, {"section", "other"}});
    out.append(QVariantMap{{"label", tr("Computer")}, {"path", "/"}, {"fx", ""}, {"icon", "M3 5h18v11H3z M8 20h8 M12 16v4"},
                           {"fg", "#475569"}, {"bg", "#E2E8F0"}, {"section", "other"}});
    return out;
}

// /run/zirah-mac/host.json, kept by zirah-mac (src/mac/macd.h)
void FileOps::readMac()
{
    QFile f(QStringLiteral("/run/zirah-mac/host.json"));
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
    QVariantList folders;
    for (const QJsonValue &v : o.value(QLatin1String("folders")).toArray()) {
        const QJsonObject d = v.toObject();
        const QString path = d.value(QLatin1String("path")).toString();
        if (!path.startsWith(QLatin1String("/run/zirah-mac/folders/")) || !QFileInfo(path).isDir()) continue;
        folders.append(QVariantMap{{"label", d.value(QLatin1String("name")).toString()}, {"path", path}, {"fx", ""},
                                   {"icon", "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M12 11v5 M9.5 13.5h5"},
                                   {"fg", "#475569"}, {"bg", "#E2E8F0"}, {"section", "mac"},
                                   {"readOnly", d.value(QLatin1String("readOnly")).toBool(true)}});
    }
    const bool vault = o.value(QLatin1String("fileVault")).toBool();
    if (folders == m_macFolders && vault == m_macFileVault) return;
    m_macFolders = folders;
    m_macFileVault = vault;
    emit macChanged();
}

bool FileOps::trashEmpty() const
{
    return QDir(trashPath()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

QString FileOps::open(const QString &path)
{
    // Files opens documents in their default app (src/common/opener.h); it
    // never runs programs.
    const QString why = zirah::openDocument(path);
    if (why.isEmpty()) recent::add(QFileInfo(path).absoluteFilePath());
    return why;
}

bool FileOps::canOpenOnce(const QString &path) const
{
    return QFileInfo::exists(QString::fromLatin1(zirah::once::kProgram)) && zirah::once::canOpen(path);
}

QString FileOps::openOnce(const QString &path)
{
    if (!zirah::once::canOpen(path)) return tr("“%1” can’t be opened that way.").arg(QFileInfo(path).fileName());
    if (zirah::launchDetached({QString::fromLatin1(zirah::once::kProgram), "open", QFileInfo(path).absoluteFilePath(), "--from", "Files", "--say"}, "zirah-once")) return {};
    return tr("“%1” didn’t open.").arg(QFileInfo(path).fileName());
}

bool FileOps::canCheckViruses() const { return QFileInfo::exists(QStringLiteral("/usr/bin/zirah-viruscheck")); }

QString FileOps::checkForViruses(const QStringList &paths)
{
    if (!paths.isEmpty() && zirah::launchDetached(QStringList{QStringLiteral("/usr/bin/zirah-viruscheck")} + paths, QStringLiteral("zirah-viruscheck"))) return {};
    return tr("The virus check didn’t start.");
}

QVariantMap FileOps::cameFrom(const QString &path) const
{
    const origin::Facts f = origin::Facts::of(path);
    if (!f.nearby && !f.remote && !f.mark.known()) return {{"known", false}};
    QVariantMap m{{"known", true}, {"site", f.mark.site()}, {"url", f.mark.url}, {"page", f.mark.page}, {"by", f.by},
                  {"from", f.nearby || f.remote ? f.device : f.mark.mailFrom}, {"newSender", f.mark.newSender && !f.mark.mailFrom.isEmpty()}};
    if (f.mark.when.isValid()) m.insert("when", FolderModel::whenText(f.mark.when.toLocalTime()));
    const QString algo = f.checksum.startsWith("sha512") ? QStringLiteral("SHA-512") : QStringLiteral("SHA-256");
    if (f.checksum.endsWith(" match")) m.insert("check", tr("%1 matches", "a checksum").arg(algo));
    else if (f.checksum.endsWith(" kept")) m.insert("check", tr("%1 didn’t match, kept anyway").arg(algo));
    const QString site = f.mark.site();
    if (f.nearby) {
        m.insert("kind", "nearby");
        m.insert("line", tr("%1, with Nearby Share", "where a file came from: a phone or computer").arg(f.device));
    } else if (f.remote) {
        // (dropped on the Zirah Remote app on that computer, by the person working here from it)
        m.insert("kind", "remote");
        m.insert("line", f.device.isEmpty() ? tr("Another computer, with Zirah Remote", "where a file came from")
                                            : tr("%1, with Zirah Remote", "where a file came from: a computer").arg(f.device));
    } else if (!f.mark.mailFrom.isEmpty()) {
        m.insert("kind", "mail");
        m.insert("line", tr("%1, by mail", "where a file came from: a person").arg(f.mark.mailFrom));
    } else if (!site.isEmpty()) {
        m.insert("kind", "web");
        m.insert("line", f.by.isEmpty() ? site : tr("%1, saved by %2", "where a file came from: a site, an app").arg(site, f.by));
    } else {
        // (made by a page's own script, or the app didn't say)
        m.insert("kind", "");
        m.insert("line", tr("The internet, saved by %1", "where a file came from").arg(f.by));
    }
    return m;
}

QString FileOps::forgetOrigin(const QString &path)
{
    if (origin::forget(path)) return {};
    return tr("“%1” can’t be changed, so it still says where it came from.").arg(QFileInfo(path).fileName());
}

QString FileOps::newFolder(const QString &dir)
{
    const QString name = uniqueIn(dir, tr("New folder"));
    if (!QDir(dir).mkdir(name)) return {};
    pushUndo({"newfolder", tr("Undo New Folder"), {}, {QDir(dir).filePath(name)}});
    return name;
}

QString FileOps::rename(const QString &path, const QString &newName)
{
    const QString name = newName.trimmed();
    const QFileInfo info(path);
    if (name.isEmpty()) return tr("Type a name.");
    if (name.contains('/')) return tr("Names can't contain “/”.");
    if (name == "." || name == "..") return tr("That name isn't allowed.");
    if (name.toUtf8().size() > 255) return tr("That name is too long.");
    if (name == info.fileName()) return {};
    QDir parent = info.dir();
    if (parent.exists(name)) return tr("There is already something called “%1” here.").arg(name);
    if (!parent.rename(info.fileName(), name)) return tr("Couldn't rename “%1”.").arg(info.fileName());
    pushUndo({"rename", tr("Undo Rename"), {qMakePair(parent.filePath(name), info.absoluteFilePath())}, {}});
    return {};
}

QString FileOps::moveToTrash(const QStringList &paths)
{
    QStringList failed;
    QList<QPair<QString, QString>> trashed;
    for (const QString &p : paths) {
        QString inTrash;
        // (on a server it would only leave an empty .Trash folder there)
        if (!hasNoTrash(p) && QFile::moveToTrash(p, &inTrash)) trashed << qMakePair(inTrash, p);
        else failed << display(p);
    }
    if (!trashed.isEmpty()) pushUndo({"trash", tr("Undo Move to Trash"), trashed, {}});
    emit trashChanged();
    if (failed.isEmpty()) return {};
    return tr("Couldn't move %1 to the Trash.").arg(failed.join(", "));
}

QString FileOps::moveToTrashQuiet(const QStringList &paths)
{
    QStringList failed;
    for (const QString &p : paths)
        if (hasNoTrash(p) || !QFile::moveToTrash(p)) failed << display(p);
    emit trashChanged();
    return failed.isEmpty() ? QString() : tr("Couldn't move %1 to the Trash.").arg(failed.join(", "));
}

QString FileOps::restore(const QStringList &trashedPaths)
{
    QStringList failed;
    for (const QString &p : trashedPaths) {
        if (!isInside(p, trashPath())) continue;
        const QString name = QFileInfo(p).fileName();
        const QString infoPath = trashRoot() + "/info/" + name + ".trashinfo";
        QString original;
        {
            QSettings info(infoPath, QSettings::IniFormat);
            original = QUrl::fromPercentEncoding(info.value("Trash Info/Path").toString().toUtf8());
        }
        if (original.isEmpty() || !original.startsWith('/')) { failed << name; continue; }
        const QString dir = QFileInfo(original).path();
        QDir().mkpath(dir);
        const QString target = dir + "/" + uniqueIn(dir, QFileInfo(original).fileName());
        if (origin::move(p, target) || (copyRecursive(p, target) && removeAny(p))) QFile::remove(infoPath);
        else failed << name;
    }
    emit trashChanged();
    return failed.isEmpty() ? QString() : tr("Couldn't put back %1.").arg(failed.join(", "));
}

QString FileOps::deleteForever(const QStringList &trashedPaths)
{
    QStringList failed;
    for (const QString &p : trashedPaths) {
        // Only things already in the Trash are ever deleted outright.
        if (!isInside(p, trashPath())) continue;
        const QString name = QFileInfo(p).fileName();
        if (removeAny(p)) QFile::remove(trashRoot() + "/info/" + name + ".trashinfo");
        else failed << name;
    }
    emit trashChanged();
    return failed.isEmpty() ? QString() : tr("Couldn't delete %1.").arg(failed.join(", "));
}

bool FileOps::hasNoTrash(const QString &path) const
{
    return netmounts::at(path).has_value();
}

QString FileOps::deleteOnServer(const QStringList &paths)
{
    if (m_busy) return tr("Wait for the copy to finish, then try again.");
    QStringList list;
    for (const QString &p : paths) {
        const auto server = netmounts::at(p);
        if (server && QDir::cleanPath(p) != server->point) list << p;   // (only there, and never all of it)
    }
    if (list.isEmpty()) return {};
    m_jobFlying.clear();
    runJob("delete", list.size() == 1 ? tr("Deleting “%1”").arg(display(list.first())) : tr("Deleting %1 items").arg(list.size()), QString(),
           [list](JobState *s) { return jobs::removeForGood(list, s); }, {});
    return {};
}

QString FileOps::emptyTrash()
{
    QStringList all;
    for (const QFileInfo &e : QDir(trashPath()).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
        all << e.absoluteFilePath();
    return deleteForever(all);
}

void FileOps::putOnClipboard(const QStringList &paths, bool cut)
{
    QList<QUrl> urls;
    QByteArray gnome = cut ? "cut" : "copy";
    for (const QString &p : paths) {
        const QUrl u = QUrl::fromLocalFile(QFileInfo(p).absoluteFilePath());
        urls << u;
        gnome += "\n" + u.toEncoded();
    }
    auto *data = new QMimeData;
    data->setUrls(urls);
    data->setData(kGnomeCopied, gnome);
    QGuiApplication::clipboard()->setMimeData(data);
}

void FileOps::copy(const QStringList &paths)
{
    putOnClipboard(paths, false);
}

void FileOps::copyPaths(const QStringList &paths)
{
    QGuiApplication::clipboard()->setText(paths.join('\n'));
}

namespace
{
/** A typed path made absolute: ~ is your home folder, the rest is from @base */
QString expandTyped(const QString &text, const QString &base)
{
    const QString t = text.trimmed();
    if (t == QLatin1String("~")) return QDir::homePath();
    if (t.startsWith(QLatin1String("~/"))) return QDir::homePath() + t.mid(1);
    if (t.startsWith('/')) return t;
    return (base == QLatin1String("/") ? QString() : base) + "/" + t;
}
}

QVariantMap FileOps::resolvePath(const QString &text, const QString &base) const
{
    const QString path = QDir::cleanPath(expandTyped(text, base));
    const QFileInfo info(path);
    return {{"path", path}, {"exists", info.exists()}, {"isDir", info.isDir()}};
}

QVariantMap FileOps::complete(const QString &text, const QString &base, int max) const
{
    const QString raw = expandTyped(text, base);
    const int slash = raw.lastIndexOf('/');
    const QString dir = QDir::cleanPath(slash <= 0 ? QStringLiteral("/") : raw.left(slash));
    const QString prefix = raw.mid(slash + 1);
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
    if (prefix.startsWith('.')) filters |= QDir::Hidden;
    QList<QFileInfo> found;
    for (const QFileInfo &e : QDir(dir).entryInfoList(filters))
        if (e.fileName().startsWith(prefix, Qt::CaseInsensitive)) found << e;
    // Folders first; the name as typed (same case) before the rest; then A to Z
    std::sort(found.begin(), found.end(), [&prefix](const QFileInfo &a, const QFileInfo &b) {
        if (a.isDir() != b.isDir()) return a.isDir();
        const bool ea = a.fileName().startsWith(prefix), eb = b.fileName().startsWith(prefix);
        if (ea != eb) return ea;
        return a.fileName().localeAwareCompare(b.fileName()) < 0;
    });
    QVariantList items;
    for (const QFileInfo &e : std::as_const(found)) {
        if (items.size() >= max) break;
        items << QVariantMap{{"name", e.fileName()}, {"path", QDir::cleanPath(dir + "/" + e.fileName())}, {"isDir", e.isDir()}};
    }
    return {{"dir", dir}, {"prefix", prefix}, {"items", items}};
}

void FileOps::cut(const QStringList &paths)
{
    putOnClipboard(paths, true);
}

bool FileOps::canPaste() const
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data || !data->hasUrls()) return false;
    for (const QUrl &u : data->urls())
        if (u.isLocalFile()) return true;
    return false;
}

void FileOps::paste(const QString &dir)
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data || !data->hasUrls()) return;
    QStringList sources;
    for (const QUrl &u : data->urls())
        if (u.isLocalFile()) sources << u.toLocalFile();
    const bool cut = data->data(kGnomeCopied).startsWith("cut");
    if (sources.isEmpty()) return;
    if (cut) QGuiApplication::clipboard()->clear();
    startJob(sources, dir, cut ? TransferMode::Move : TransferMode::Copy, cut);
}

bool FileOps::takesThings(const QString &dir) const
{
    // A server that's busy with a copy answers late, and the window would
    // wait for it: the copy itself says if nothing can be put there
    if (m_busy && netmounts::at(dir)) return true;
    const QFileInfo info(dir);
    return info.isDir() && info.isWritable();
}

QString FileOps::copyTo(const QStringList &paths, const QString &dir)
{
    if (!takesThings(dir)) return tr("Nothing can be put in “%1”.").arg(display(dir));
    startJob(paths, dir, TransferMode::Copy);
    return {};
}

QString FileOps::moveTo(const QStringList &paths, const QString &dir)
{
    if (!takesThings(dir)) return tr("Nothing can be put in “%1”.").arg(display(dir));
    const QString target = QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
    for (const QString &p : paths) {
        const QString from = QDir::cleanPath(QFileInfo(p).absoluteFilePath());
        if (from == target || target.startsWith(from + "/")) return tr("A folder can’t go inside itself.");
    }
    startJob(paths, dir, TransferMode::Move);
    return {};
}

bool FileOps::canTransfer(const QStringList &paths, const QString &dir) const
{
    const QString target = QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
    if (paths.isEmpty() || !takesThings(target)) return false;
    const bool copying = QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier;
    for (const QString &p : paths) {
        const QString from = QDir::cleanPath(QFileInfo(p).absoluteFilePath());
        if (from == target || target.startsWith(from + "/")) return false;   // not into itself
        if (!copying && QDir::cleanPath(QFileInfo(from).absolutePath()) == target) continue;   // already there
        return true;
    }
    return false;
}

QString FileOps::transfer(const QStringList &paths, const QString &dir)
{
    const QString target = QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
    if (!QFileInfo(target).isDir() || !QFileInfo(target).isWritable())
        return tr("Nothing can be put in “%1”.").arg(display(target).isEmpty() ? target : display(target));
    const bool copying = QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier;
    QStringList sources;
    for (const QString &p : paths) {
        const QString from = QDir::cleanPath(QFileInfo(p).absoluteFilePath());
        if (from == target || target.startsWith(from + "/")) return tr("A folder can’t go inside itself.");
        if (!copying && QDir::cleanPath(QFileInfo(from).absolutePath()) == target) continue;
        sources << from;
    }
    if (sources.isEmpty()) return {};
    startJob(sources, target, copying ? TransferMode::Copy : TransferMode::DropMove);
    return {};
}

/** Where a folder is, as a person would say it: its own name (or Home, or
    a drive's or a server's), what it's on, and how to draw it */
QVariantMap FileOps::placeLook(const QString &dir)
{
    if (const auto server = netmounts::at(dir)) {
        const QString name = dir == server->point ? netmounts::folderName(*server) : display(dir);
        return {{"name", name}, {"on", name == server->host ? tr("Server") : server->host}, {"kind", "server"}};
    }
    if (dir == QDir::homePath()) return {{"name", tr("Home")}, {"on", tr("This computer")}, {"kind", "home"}};
    const QStorageInfo volume(dir);
    if (dir.startsWith(QLatin1String("/media/")) || dir.startsWith(QLatin1String("/run/media/"))) {
        const QString drive = volume.displayName() == volume.rootPath() ? display(volume.rootPath()) : volume.displayName();
        return {{"name", volume.rootPath() == dir ? drive : display(dir)}, {"on", volume.rootPath() == dir ? tr("Drive") : drive}, {"kind", "drive"}};
    }
    return {{"name", display(dir).isEmpty() ? dir : display(dir)}, {"on", tr("This computer")}, {"kind", "folder"}};
}

QVariantMap FileOps::sideOf(const QString &path) const
{
    QVariantMap out;
    QVariantList crumbs;
    const auto crumb = [&crumbs](const QString &label, const QString &to) { crumbs << QVariantMap{{"label", label}, {"path", to}}; };
    const auto isIn = [&path](const QString &root) { return path == root || path.startsWith(root == QLatin1String("/") ? root : root + "/"); };
    QString root;
    if (const auto server = netmounts::at(path)) {
        root = server->point;
        out = {{"kind", "server"}, {"place", server->host}, {"net", server->kind}};
        QStringList above = server->remote.split('/', Qt::SkipEmptyParts);
        const QString top = !above.isEmpty() ? above.takeLast() : server->remote.isEmpty() ? tr("Home") : QStringLiteral("/");
        for (const QString &a : std::as_const(above)) crumb(a, QString());
        crumb(top, root);
    }
    if (root.isEmpty())
        for (const QVariant &v : m_drives) {
            const QVariantMap d = v.toMap();
            const QString at = d.value("path").toString();
            if (at.isEmpty() || !isIn(at)) continue;
            root = at;
            out = {{"kind", "drive"}, {"place", d.value("name")}};
            crumb(d.value("name").toString(), root);
            break;
        }
    if (root.isEmpty()) {
        const bool home = isIn(QDir::homePath());
        root = home ? QDir::homePath() : QStringLiteral("/");
        out = {{"kind", home ? "home" : "computer"}, {"place", tr("This computer")}};
        crumb(home ? tr("Home") : tr("Computer"), root);
    }
    QString at = root == QLatin1String("/") ? QString() : root;
    for (const QString &name : path.mid(root.size()).split('/', Qt::SkipEmptyParts)) {
        at += "/" + name;
        crumb(name, at);
    }
    out.insert("root", root);
    out.insert("name", crumbs.last().toMap().value("label"));
    out.insert("crumbs", crumbs);
    return out;
}

void FileOps::startJob(const QStringList &sources, const QString &dir, TransferMode mode, bool cut)
{
    if (sources.isEmpty()) return;
    const Transfer t{sources, QDir::cleanPath(QFileInfo(dir).absoluteFilePath()), mode, cut};
    if (m_busy || m_waiting) {
        m_next << t;
        emit nextJobsChanged();
        return;
    }
    runTransfer(t, {}, true);
}

void FileOps::startNext()
{
    if (m_busy || m_waiting || m_next.isEmpty()) return;
    const Transfer t = m_next.takeFirst();
    emit nextJobsChanged();
    runTransfer(t, {}, true);
}

QStringList FileOps::nextJobs() const
{
    QStringList out;
    for (const Transfer &t : m_next) {
        const QString what = t.sources.size() == 1 ? "“" + display(t.sources.first()) + "”" : tr("%1 items").arg(t.sources.size());
        out << tr("Next: %1 to “%2”").arg(what, placeLook(t.target).value("name").toString());
    }
    return out;
}

void FileOps::dropNext(int index)
{
    if (index < 0 || index >= m_next.size()) return;
    const Transfer t = m_next.takeAt(index);
    emit nextJobsChanged();
    // Cut, and not pasted after all: it can still be pasted somewhere else
    const QMimeData *now = QGuiApplication::clipboard()->mimeData();
    if (t.cut && (!now || now->formats().isEmpty())) putOnClipboard(t.sources, true);
    emit notSent(t.sources);
}

void FileOps::runTransfer(const Transfer &t, const QHash<QString, Answer> &answers, bool ask)
{
    // A window without the question (an app's Open and Save: src/portal) keeps both
    ask = ask && isSignalConnected(QMetaMethod::fromSignal(&FileOps::asked));
    QStringList going;
    for (const QString &s : t.sources)
        if (answers.value(QDir::cleanPath(QFileInfo(s).absoluteFilePath()), Answer::KeepBoth) != Answer::Skip) going << s;
    // (dropped from another disk: copied, and the originals stay)
    bool copying = t.mode == TransferMode::Copy;
    if (t.mode == TransferMode::DropMove)
        copying = std::none_of(going.cbegin(), going.cend(), [&t](const QString &s) { return jobs::sameDisk(s, t.target); });
    if (going.isEmpty()) {
        emit done(copying ? tr("Nothing was copied.") : tr("Nothing was moved."));
        startNext();
        return;
    }
    const QString trash = trashPath(), where = placeLook(t.target).value("name").toString();
    const QString what = going.size() == 1 ? "“" + display(going.first()) + "”" : tr("%1 items").arg(going.size());
    const QString title = (copying ? tr("Copying %1 to “%2”") : tr("Moving %1 to “%2”")).arg(what, where);
    const QString doneText = (copying ? tr("Copied %1 to “%2”.") : tr("Moved %1 to “%2”.")).arg(what, where);
    m_jobFlying.clear();
    for (const QString &s : going.first(std::min<qsizetype>(3, going.size()))) {
        const QFileInfo info(s);
        m_jobFlying << looksOf(s, info.isDir() && !info.isSymLink(), info.size(), info.lastModified().toMSecsSinceEpoch());
    }
    runJob(copying ? "copy" : "move", title, doneText,
           [t, trash, answers, ask](JobState *s) {
               JobResult r;
               if (ask) r.clashes = jobs::findClashes(t.sources, t.target, s);
               if (!r.clashes.isEmpty() && !s->cancel) return r;
               return jobs::transfer(t.sources, t.target, t.mode, trash, s, answers);
           },
           [this, t, copying](const JobResult &r) {
               if (!r.clashes.isEmpty()) {
                   m_waiting = t;
                   m_waiting->clashes = r.clashes;
                   emit asked(questionOf(*m_waiting));
                   return;
               }
               if (r.made.isEmpty() && r.moved.isEmpty() && r.replacedCount == 0) emit notSent(t.sources);
               if (r.replacedCount > 0) m_jobDone += " " + tr("Replaced: %1.").arg(QLocale().toString(r.replacedCount));
               // What was replaced goes back with the step that replaced it
               QSet<QString> movedTo;
               for (const auto &p : r.moved) movedTo.insert(p.first);
               UndoStep move{"move", tr("Undo Move"), r.moved, {}}, copy{"copy", copying ? tr("Undo Copy") : tr("Undo Move"), {}, r.made};
               for (const auto &p : r.replaced) (movedTo.contains(p.second) ? move : copy).replaced << p;
               (r.moved.isEmpty() ? copy : move).lost = r.lostCount > 0;
               if (!r.moved.isEmpty()) pushUndo(move);
               copy.from = r.madeFrom;
               if (!r.made.isEmpty()) pushUndo(copy);
           });
}

/** How to draw one of them, and what it says under it */
QVariantMap FileOps::looksOf(const QString &path, bool folder, qint64 size, qint64 time)
{
    const QVariantMap look = FolderModel::lookOf(path, folder, size);
    return {{"path", path}, {"kind", look.value("kind")}, {"thumb", look.value("thumb")}, {"modified", double(time)},
            {"sizeText", folder ? QString() : FolderModel::sizeText(size)},
            {"whenText", FolderModel::whenText(QDateTime::fromMSecsSinceEpoch(time))}};
}

QVariantMap FileOps::questionOf(const Transfer &t) const
{
    const bool trash = jobs::placeOf(t.target, trashPath()).trash;
    const bool moving = t.mode == TransferMode::Move
                     || (t.mode == TransferMode::DropMove && std::any_of(t.sources.cbegin(), t.sources.cend(), [&t](const QString &s) { return jobs::sameDisk(s, t.target); }));
    QVariantList items;
    for (const Clash &c : t.clashes) {
        const qint64 later = c.fromTime - c.toTime;
        const bool close = qAbs(later) <= 2000;   // (FAT and SFTP don't keep times to the millisecond)
        items << QVariantMap{{"from", c.from}, {"name", c.name}, {"both", c.both}, {"folder", c.fromDir && c.toDir}, {"canReplace", c.canReplace},
                             {"newer", c.fromDir || c.toDir ? QString() : !close ? (later > 0 ? "new" : "old") : c.fromSize == c.toSize ? "same" : ""},
                             {"files", c.files}, {"there", c.there}, {"newerThere", c.newerThere}, {"atLeast", c.atLeast}, {"link", c.toLink},
                             {"hereLines", c.toLines}, {"comingLines", c.fromLines}, {"firstLine", c.firstLine},
                             {"here", looksOf(c.to, c.toDir, c.toSize, c.toTime)}, {"coming", looksOf(c.from, c.fromDir, c.fromSize, c.fromTime)}};
    }
    // What's on its way, for the picture: the first few of everything that's copied
    QVariantList flying;
    for (const QString &s : t.sources) {
        if (flying.size() >= 5) break;
        const QFileInfo info(s);
        flying << looksOf(s, info.isDir() && !info.isSymLink(), info.size(), info.lastModified().toMSecsSinceEpoch());
    }
    return {{"to", placeLook(t.target)}, {"from", placeLook(QFileInfo(t.sources.first()).absolutePath())}, {"moving", moving},
            {"count", int(t.sources.size())}, {"others", int(t.sources.size() - t.clashes.size())}, {"trash", trash},
            {"flying", flying}, {"items", items}};
}

void FileOps::answer(const QString &all, const QVariantMap &each)
{
    if (!m_waiting) return;
    const Transfer t = *m_waiting;
    m_waiting.reset();
    QHash<QString, Answer> answers;
    for (const Clash &c : t.clashes) {
        const QString a = each.value(c.from, all).toString();
        answers.insert(c.from, a == QLatin1String("skip") ? Answer::Skip : a == QLatin1String("replace") && c.canReplace ? Answer::Replace : Answer::KeepBoth);
    }
    runTransfer(t, answers, false);
}

void FileOps::cancelAnswer()
{
    if (!m_waiting) return;
    m_next.prepend(*m_waiting);
    m_waiting.reset();
    dropNext(0);
    startNext();
}

bool FileOps::rootIsEncrypted()
{
    // Find what "/" is mounted from, then walk down device-mapper layers
    // (LVM and the like) looking for a dm-crypt one.
    QFile mounts("/proc/self/mountinfo");
    if (!mounts.open(QIODevice::ReadOnly)) return false;
    QString source;
    // readAll, not atEnd()/readLine(): /proc files report size 0, so QFile's
    // atEnd() is true before anything was read (the disk always read as
    // "not encrypted")
    for (const QByteArray &raw : mounts.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw);
        const QStringList f = line.split(' ');
        if (f.size() < 10 || f.at(4) != "/") continue;
        const int dash = f.indexOf("-");
        if (dash > 0 && dash + 2 < f.size()) source = f.at(dash + 2);
    }
    if (!source.startsWith("/dev/")) return false;
    const QString dev = QFileInfo(QFileInfo(source).canonicalFilePath()).fileName();

    std::function<bool(const QString &, int)> crypt = [&](const QString &name, int depth) -> bool {
        if (depth > 6 || name.isEmpty()) return false;
        QFile uuid("/sys/class/block/" + name + "/dm/uuid");
        if (uuid.open(QIODevice::ReadOnly) && uuid.readAll().startsWith("CRYPT-")) return true;
        for (const QString &slave : QDir("/sys/class/block/" + name + "/slaves").entryList(QDir::NoDotAndDotDot | QDir::AllEntries))
            if (crypt(slave, depth + 1)) return true;
        return false;
    };
    return crypt(dev, 0);
}

QString FileOps::setAsWallpaper(const QString &path)
{
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "SetWallpaperFromFile");
    m.setArguments({path});
    const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    if (reply.type() == QDBusMessage::ErrorMessage) return tr("The desktop isn’t running, so the wallpaper can’t change.");
    return reply.arguments().value(0).toString();
}

QStringList FileOps::localPaths(const QList<QUrl> &urls) const
{
    QStringList out;
    for (const QUrl &u : urls)
        if (u.isLocalFile()) out << u.toLocalFile();
    return out;
}

QStringList FileOps::packagesIn(const QList<QUrl> &urls) const
{
    QStringList out;
    for (const QString &path : localPaths(urls))
        if (!zirah::packageKind(path).isEmpty()) out << path;
    return out;
}

QString FileOps::installPackage(const QString &path)
{
    if (zirah::packageKind(path).isEmpty()) return tr("“%1” isn’t a software package.").arg(display(path));
    // The installer asks the one question; nothing is installed without it
    if (zirah::launchApp("org.zirah.Installer", {"--install", path})) return {};
    const QString installer = QStandardPaths::findExecutable("zirah-installer");
    if (!installer.isEmpty() && zirah::launchDetached({installer, "--install", path}, "org.zirah.Installer")) return {};
    return tr("Zirah’s installer is missing, so nothing was installed.");
}

QString FileOps::openApp(const QString &appId)
{
    if (zirah::launchApp(appId)) return {};
    return tr("%1 didn’t start.").arg(zirah::appName(appId));
}

QString FileOps::sendNearby(const QStringList &paths)
{
    if (paths.isEmpty()) return {};
    if (zirah::launchApp(QStringLiteral("org.zirah.Nearby"), paths)) return {};
    return tr("Nearby Share didn’t start.");
}

void FileOps::readRemoteComputers()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/Remote"),
                                                    QStringLiteral("org.zirah.Shell.Remote"), QStringLiteral("Computers"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        QVariantList list;
        if (!reply.isError()) {
            for (const QJsonValue &v : QJsonDocument::fromJson(reply.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                const QString id = o.value(QLatin1String("id")).toString(), name = o.value(QLatin1String("name")).toString().left(64);
                if (!id.isEmpty() && !name.isEmpty() && list.size() < 8) list.append(QVariantMap{{"id", id}, {"name", name}});
            }
        }
        if (list != m_remote) {
            m_remote = list;
            emit remoteComputersChanged();
        }
    });
}

QString FileOps::sendToComputer(const QString &id, const QStringList &paths)
{
    QString name;
    for (const QVariant &v : std::as_const(m_remote))
        if (v.toMap().value("id").toString() == id) name = v.toMap().value("name").toString();
    if (name.isEmpty()) return tr("That computer isn’t connected any more.");
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/Remote"),
                                                    QStringLiteral("org.zirah.Shell.Remote"), QStringLiteral("SendTo"));
    m.setArguments({id, paths});
    const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 15000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) return tr("The desktop isn’t running, so nothing was sent.");
    const QJsonObject o = QJsonDocument::fromJson(reply.arguments().constFirst().toString().toUtf8()).object();
    const QString error = o.value(QLatin1String("error")).toString();
    if (error == QLatin1String("gone")) return tr("%1 isn’t connected any more.").arg(name);
    if (error == QLatin1String("locked")) return tr("Nothing goes to another computer while this one is locked.");
    if (error == QLatin1String("many")) return tr("That’s too many at once: send at most 1,000 files.");
    if (!error.isEmpty()) return tr("Nothing was sent.");
    const int sent = o.value(QLatin1String("sent")).toInt();
    const QJsonArray skipped = o.value(QLatin1String("skipped")).toArray();
    auto why = [](const QString &w) {
        return w == QLatin1String("folder") ? tr("folders don’t go, the files in them do")
             : w == QLatin1String("theirs") ? tr("only your own files go")
             : w == QLatin1String("big") ? tr("it’s over 16 GB")
             : w == QLatin1String("special") || w == QLatin1String("link") ? tr("it isn’t a file")
             : w == QLatin1String("many") ? tr("too many at once")
             : tr("it can’t be read");
    };
    QString said = sent ? tr("Sending %n file(s) to %1. They go into its Downloads.", "", sent).arg(name) : QString();
    if (!skipped.isEmpty()) {
        const QJsonObject first = skipped.first().toObject();
        const QString one = skipped.size() == 1 ? tr("“%1” didn’t go: %2.").arg(first.value(QLatin1String("name")).toString().left(80), why(first.value(QLatin1String("why")).toString()))
                                                : tr("%n didn’t go (the first: %1).", "", int(skipped.size())).arg(why(first.value(QLatin1String("why")).toString()));
        said = said.isEmpty() ? one : said + u' ' + one;
    }
    return said;
}

QString FileOps::uninstallApp(const QString &appId)
{
    QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "Uninstall");
    m.setArguments({appId});
    const QDBusMessage reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    if (reply.type() == QDBusMessage::ErrorMessage) return tr("The desktop isn’t running, so apps can’t be uninstalled from here.");
    return {};
}
