// SPDX-License-Identifier: GPL-3.0-or-later
#include "copies.h"
#include "doctorapp.h"
#include "findings.h"
#include "logbook.h"
#include "space.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>
#include <QtConcurrent>

#include <sys/stat.h>

using namespace doctor::copies;

static CopyFinder *g_copies = nullptr;

namespace
{
QString kindOf(const QString &path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    static const QStringList pictures{"jpg", "jpeg", "png", "webp", "gif", "heic", "heif", "tif", "tiff", "bmp", "avif"};
    static const QStringList videos{"mp4", "mkv", "mov", "webm", "avi", "m4v", "mpg", "mpeg"};
    static const QStringList archives{"zip", "tar", "gz", "tgz", "xz", "zst", "7z", "rar", "bz2", "iso", "img"};
    static const QStringList docs{"pdf", "odt", "ods", "odp", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "txt", "md", "epub"};
    if (pictures.contains(s)) return QStringLiteral("image");
    if (videos.contains(s)) return QStringLiteral("video");
    if (archives.contains(s)) return QStringLiteral("archive");
    if (docs.contains(s)) return QStringLiteral("doc");
    return QStringLiteral("other");
}

bool unchanged(const File &f)
{
    struct stat sb;
    return ::lstat(QFile::encodeName(f.path).constData(), &sb) == 0 && S_ISREG(sb.st_mode) && qint64(sb.st_size) == f.size
           && qint64(sb.st_mtime) == f.mtime;
}
}

CopyFinder::CopyFinder(QObject *parent) : DoctorArea(QStringLiteral("copies"), parent)
{
    m_pool.setMaxThreadCount(1);
}

CopyFinder::~CopyFinder()
{
    if (m_stop) m_stop->store(true);
    m_pool.waitForDone(3000);
}

CopyFinder *CopyFinder::instance()
{
    if (!g_copies) g_copies = new CopyFinder(qApp);
    QJSEngine::setObjectOwnership(g_copies, QJSEngine::CppOwnership);
    return g_copies;
}

QVariantList CopyFinder::groups() const
{
    QVariantList out;
    for (int i = 0; i < m_groups.size(); ++i) {
        const Group &g = m_groups.at(i);
        QVariantList files;
        for (const File &f : g.files)
            files << QVariantMap{{"path", f.path}, {"folder", QFileInfo(f.path).path()}, {"day", DoctorApp::instance()->day(f.mtime)}};
        const File &kept = g.files.at(g.keep);
        out << QVariantMap{{"index", i}, {"name", QFileInfo(kept.path).fileName()}, {"path", kept.path}, {"kind", kindOf(kept.path)},
                           {"each", doctor::size(g.size)}, {"bytes", g.size}, {"spare", g.spare()}, {"spareText", doctor::size(g.spare())},
                           {"count", int(g.files.size())}, {"keep", g.keep}, {"files", files}};
    }
    return out;
}

int CopyFinder::copyCount() const
{
    int n = 0;
    for (const Group &g : m_groups) n += int(g.files.size()) - 1;
    return n;
}

qint64 CopyFinder::spareBytes() const
{
    qint64 n = 0;
    for (const Group &g : m_groups) n += g.spare();
    return n;
}

QVariantMap CopyFinder::counts() const
{
    return {{"looked", m_counts.looked}, {"sameSize", m_counts.sameSize}, {"sameEdges", m_counts.sameEdges},
            {"sameHash", m_counts.sameHash}, {"exact", m_counts.exact}};
}

void CopyFinder::lookAgain() { start(false); }

void CopyFinder::stop()
{
    if (m_stop) m_stop->store(true);
}

void CopyFinder::checkUp()
{
    setChecking(true);
    m_forCheckUp = true;
    if (!m_busy) start(true);
}

void CopyFinder::stopCheckUp() { stop(); }

void CopyFinder::act(const QString &name)
{
    if (name == QLatin1String("look")) {
        DoctorApp::instance()->go(QStringLiteral("copies"));
        lookAgain();
    } else if (name == QLatin1String("review")) {
        DoctorApp::instance()->go(QStringLiteral("copies"));
        m_reviewAsked = true;
        emit changed();
    }
}

void CopyFinder::reviewShown()
{
    if (!m_reviewAsked) return;
    m_reviewAsked = false;
    emit changed();
}

void CopyFinder::start(bool forCheckUp)
{
    if (m_busy) return;
    m_busy = true;
    m_forCheckUp = m_forCheckUp || forCheckUp;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_progress = tr("Looking at your files…");
    m_fraction = -1;
    emit changed();
    auto stop = m_stop;
    QPointer<CopyFinder> self(this);
    auto say = [self](const QString &words, double fraction) {
        QMetaObject::invokeMethod(qApp, [self, words, fraction] {
            if (!self || !self->m_busy) return;
            self->m_progress = words;
            self->m_fraction = fraction;
            emit self->changed();
            emit self->checkUpProgress(words, fraction);
        }, Qt::QueuedConnection);
    };
    struct Found
    {
        QList<Group> groups;
        Counts counts;
        bool stopped = false;
    };
    auto *w = new QFutureWatcher<Found>(this);
    connect(w, &QFutureWatcher<Found>::finished, this, [this, w] {
        w->deleteLater();
        const Found f = w->result();
        m_busy = false;
        m_looked = true;
        m_stopped = f.stopped;
        m_groups = f.groups;
        m_counts = f.counts;
        m_progress.clear();
        m_fraction = -1;
        emit changed();
        refreshGlance();
        if (m_forCheckUp) finishWithFindings();
    });
    const QString home = QDir::homePath();
    w->setFuture(QtConcurrent::run(&m_pool, [stop, say, home] {
        Gentle gentle;
        QElapsedTimer clock;
        clock.start();
        qint64 last = -1000;
        // At most a few words a second
        const Progress progress = [&](int stage, qint64 done, qint64 total) {
            if (clock.elapsed() - last < 250 && done != total) return;
            last = clock.elapsed();
            const QString n = QLocale().toString(qlonglong(done));
            if (stage == 0) say(doctorui::counted(int(done), tr("Looked at 1 file"), tr("Looked at %1 files").arg(n)), -1);
            else say(tr("Compared %1 of %2 files").arg(n, QLocale().toString(qlonglong(total))), total > 0 ? double(done) / double(total) : -1);
        };
        Found out;
        const QList<File> files = candidates(home, {home + QStringLiteral("/Linux files"), home + QStringLiteral("/Virtual machines")},
                                             kLeast, progress, stop.get());
        if (!stop->load()) out.groups = findCopies(files, home, progress, stop.get(), &out.counts);
        out.stopped = stop->load();
        return out;
    }));
}

void CopyFinder::keep(int group, int file)
{
    if (group < 0 || group >= m_groups.size() || file < 0 || file >= m_groups.at(group).files.size()) return;
    m_groups[group].keep = file;
    emit changed();
}

QVariantList CopyFinder::review() const
{
    QVariantList out;
    for (const Group &g : m_groups) {
        const File &kept = g.files.at(g.keep);
        for (int i = 0; i < g.files.size(); ++i) {
            if (i == g.keep) continue;
            const File &f = g.files.at(i);
            const QString kind = kindOf(f.path);
            const QString icon = kind == QLatin1String("image") ? QStringLiteral("image") : kind == QLatin1String("video") ? QStringLiteral("film")
                               : kind == QLatin1String("archive") ? QStringLiteral("zip") : QStringLiteral("doc");
            out << QVariantMap{{"key", QStringLiteral("copy:") + f.path}, {"area", QStringLiteral("space")}, {"icon", icon},
                               {"name", QFileInfo(f.path).fileName()}, {"path", f.path},
                               {"detail", tr("The same as the one in %1, which stays").arg(DoctorApp::instance()->where(QFileInfo(kept.path).path()))},
                               {"bytes", f.size}, {"size", doctor::size(f.size)}, {"where", QStringLiteral("trash")},
                               {"back", tr("From the Trash, or Undo in the Doctor’s log")}, {"ticked", true}, {"admin", false}};
        }
    }
    return out;
}

void CopyFinder::trash(const QStringList &keys)
{
    if (m_working || keys.isEmpty()) return;
    // Each copy with the one that stays: a copy only goes while its kept twin is still there, as it was
    QList<QPair<File, File>> jobs;
    for (const Group &g : std::as_const(m_groups))
        for (int i = 0; i < g.files.size(); ++i)
            if (i != g.keep && keys.contains(QStringLiteral("copy:") + g.files.at(i).path)) jobs << qMakePair(g.files.at(i), g.files.at(g.keep));
    if (jobs.isEmpty()) return;
    m_working = true;
    emit changed();
    struct Outcome
    {
        QJsonArray items;
        QStringList gone, why;
        qint64 bytes = 0;
    };
    const QString logDir = LogBook::instance()->log().dir();
    auto *w = new QFutureWatcher<Outcome>(this);
    connect(w, &QFutureWatcher<Outcome>::finished, this, [this, w] {
        w->deleteLater();
        const Outcome o = w->result();
        m_working = false;
        const int n = int(o.items.size());
        if (n > 0) {
            LogBook::instance()->record(QJsonObject{
                {"title", doctorui::counted(n, tr("Moved 1 exact copy to the Trash · %1"), tr("Moved %n exact copies to the Trash · %1", nullptr, n)).arg(doctor::size(o.bytes))},
                {"text", tr("Your files: they’re in the Trash, not here")}, {"from", QStringLiteral("copies")}, {"items", o.items},
                {"undo", QJsonObject{{"kind", QStringLiteral("items")}}}});
        }
        // What went leaves its group; a group of one is no group
        for (Group &g : m_groups) {
            const QString keptPath = g.files.at(g.keep).path;
            g.files.removeIf([&](const File &f) { return o.gone.contains(f.path); });
            for (int i = 0; i < g.files.size(); ++i) if (g.files.at(i).path == keptPath) g.keep = i;
            if (g.keep >= g.files.size()) g.keep = 0;
        }
        m_groups.removeIf([](const Group &g) { return g.files.size() < 2; });
        emit changed();
        refreshGlance();
        QString said = n > 0 ? doctorui::counted(n, tr("1 copy is in the Trash now."), tr("%n copies are in the Trash now.", nullptr, n)) : QString();
        if (!o.why.isEmpty()) said = (said.isEmpty() ? QString() : said + u' ') + o.why.first();
        if (!said.isEmpty()) DoctorApp::instance()->say(said);
        if (spareBytes() < 100LL * 1000 * 1000) emit fixed(QStringLiteral("copies.found"));
    });
    w->setFuture(QtConcurrent::run([jobs, logDir] {
        Outcome o;
        doctor::Log log(logDir);
        int changedSince = 0;
        for (const auto &j : jobs) {
            if (!unchanged(j.first) || !unchanged(j.second)) { ++changedSince; continue; }
            QJsonObject item{{"name", QFileInfo(j.first.path).fileName()}};
            QString why;
            if (log.trash(j.first.path, item, &why)) {
                o.items.append(item);
                o.gone << j.first.path;
                o.bytes += j.first.size;
            } else {
                o.why << tr("%1 stayed: %2").arg(QFileInfo(j.first.path).fileName(), why);
            }
        }
        if (changedSince > 0)
            o.why.prepend(doctorui::counted(changedSince, tr("1 copy stayed: it or its twin changed since they were compared."),
                                            tr("%n copies stayed: they or their twins changed since they were compared.", nullptr, changedSince)));
        return o;
    }));
}

void CopyFinder::refreshGlance()
{
    if (!m_looked) {
        setGlance({{"tone", "none"}, {"toneText", QString()}, {"foot", tr("Not looked for yet")}, {"groups", 0}, {"copies", 0}, {"spare", 0}, {"spareText", QString()}});
        return;
    }
    const qint64 spare = spareBytes();
    const bool worth = spare >= 100LL * 1000 * 1000;
    setGlance({{"tone", worth ? "warn" : "ok"}, {"toneText", worth ? tr("Worth a look") : tr("Fine", "result")},
               {"foot", copyCount() == 0 ? tr("No exact copies") : tr("%1 in copies").arg(doctor::size(spare))},
               {"groups", groupCount()}, {"copies", copyCount()}, {"spare", spare}, {"spareText", doctor::size(spare)}});
}

void CopyFinder::finishWithFindings()
{
    m_forCheckUp = false;
    QVariantList found, fine;
    const qint64 spare = spareBytes();
    const int groups = groupCount(), copies = copyCount();
    if (spare >= 100LL * 1000 * 1000) {
        QVariantMap f = doctor::finding(QStringLiteral("copies.found"), QStringLiteral("copies"),
                                        spare >= 5LL * 1000 * 1000 * 1000 ? QStringLiteral("warn") : QStringLiteral("info"),
                                        doctorui::counted(groups, tr("Exact copies of one file: %1").arg(doctor::size(spare)),
                                                          tr("Exact copies: %1 in %n groups", nullptr, groups).arg(doctor::size(spare))),
                                        tr("The same bytes in different places. Doctor keeps one of each; the copies go to the Trash, after you’ve seen them."),
                                        30, {doctor::action(QStringLiteral("go:copies"), tr("See the copies"), true)});
        f.insert("short", tr("%1 in copies").arg(doctor::size(spare)));
        found << f;
    } else if (copies > 0) {
        fine << doctor::fine(QStringLiteral("copies"), tr("Only %1 in exact copies").arg(doctor::size(spare)));
    } else if (!m_stopped) {
        fine << doctor::fine(QStringLiteral("copies"), tr("No exact copies of 1 MB or more"));
    }
    finishCheckUp(found, fine);
}
