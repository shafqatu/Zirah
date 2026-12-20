#include "foldercompare.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QtConcurrentRun>

namespace
{
constexpr qint64 kSameTime = 2000;   // ms: FAT and SFTP don't keep times closer than this
constexpr int kAllFolders = 30000;   // ms for all the folders of one look

bool realFolder(const QFileInfo &info)
{
    return info.isDir() && !info.isSymLink();
}

struct Look {
    bool here = false, there = false, different = false;   // who has something new; something that's neither
    bool unfinished = false;
    int seen = 0;
    bool settled() const { return different || (here && there); }
};

void lookThrough(const QString &a, const QString &b, Look *l, const std::function<bool()> &stop, const QElapsedTimer &clock, int ms, int most)
{
    const QDir::Filters all = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
    const auto enough = [&] {
        if (!l->unfinished && (stop() || clock.elapsed() > ms || l->seen > most)) l->unfinished = true;
        return l->unfinished || l->settled();
    };
    if (enough()) return;
    QHash<QString, QFileInfo> there;
    for (const QFileInfo &e : QDir(b).entryInfoList(all, QDir::Unsorted)) there.insert(e.fileName(), e);
    if (enough()) return;
    QList<QPair<QString, QString>> folders;
    for (const QFileInfo &e : QDir(a).entryInfoList(all, QDir::Unsorted)) {
        ++l->seen;
        if (enough()) return;
        const auto o = there.constFind(e.fileName());
        if (o == there.constEnd()) { l->here = true; continue; }
        const QFileInfo other = *o;
        there.erase(o);
        if (realFolder(e) != realFolder(other) || e.isSymLink() != other.isSymLink()) { l->different = true; continue; }
        if (e.isSymLink()) continue;   // (two links: neither is followed)
        if (realFolder(e)) { folders << qMakePair(e.filePath(), other.filePath()); continue; }
        switch (compare::files({false, e.size(), e.lastModified().toMSecsSinceEpoch()}, {false, other.size(), other.lastModified().toMSecsSinceEpoch()})) {
        case compare::Mark::Newer: l->here = true; break;
        case compare::Mark::Older: l->there = true; break;
        case compare::Mark::Different: l->different = true; break;
        default: break;
        }
    }
    if (!there.isEmpty()) l->there = true;
    for (const auto &f : std::as_const(folders)) {
        if (enough()) return;
        lookThrough(f.first, f.second, l, stop, clock, ms, most);
    }
}
}

namespace compare
{
Mark files(const Entry &here, const Entry &there)
{
    if (here.dir != there.dir) return Mark::Different;
    const qint64 later = here.modified - there.modified;
    if (qAbs(later) <= kSameTime) return here.size == there.size ? Mark::Same : Mark::Different;
    return later > 0 ? Mark::Newer : Mark::Older;
}

Mark trees(const QString &here, const QString &there, const std::function<bool()> &stop, int ms, int most)
{
    QElapsedTimer clock;
    clock.start();
    Look l;
    lookThrough(here, there, &l, stop, clock, ms, most);
    if (l.settled()) return Mark::Different;
    if (l.unfinished) return Mark::None;
    return l.here ? Mark::Newer : l.there ? Mark::Older : Mark::Same;
}

Mark turned(Mark mark)
{
    return mark == Mark::Newer ? Mark::Older : mark == Mark::Older ? Mark::Newer : mark;
}

QString word(Mark mark)
{
    switch (mark) {
    case Mark::Only: return QStringLiteral("only");
    case Mark::Newer: return QStringLiteral("newer");
    case Mark::Older: return QStringLiteral("older");
    case Mark::Same: return QStringLiteral("same");
    case Mark::Different: return QStringLiteral("different");
    case Mark::None: break;
    }
    return {};
}
}

using compare::Mark;

FolderCompare::FolderCompare(QObject *parent) : QObject(parent)
{
    // Both sides often change together (a copy has ended): one look for both
    m_soon.setSingleShot(true);
    m_soon.setInterval(60);
    connect(&m_soon, &QTimer::timeout, this, &FolderCompare::refresh);
    connect(&m_walk, &QFutureWatcherBase::resultReadyAt, this, [this](int i) {
        const Found f = m_walk.resultAt(i);
        if (m_walk.isCanceled()) return;
        m_folders.insert(f.first, f.second);
        show();
    });
    connect(&m_walk, &QFutureWatcherBase::started, this, &FolderCompare::lookingChanged);
    connect(&m_walk, &QFutureWatcherBase::finished, this, [this] {
        emit lookingChanged();
        if (m_again) look();
    });
}

FolderCompare::~FolderCompare()
{
    m_walk.cancel();   // (it looks before each thing; not waited for, as a server may not answer)
}

void FolderCompare::setSide(int which, FolderModel *model)
{
    Side &s = m_side[which];
    if (s.model == model) return;
    if (s.model) s.model->disconnect(this);
    s = Side();
    s.model = model;
    if (model) {
        connect(model, &FolderModel::contentsChanged, &m_soon, qOverload<>(&QTimer::start));
        connect(model, &FolderModel::pathChanged, &m_soon, qOverload<>(&QTimer::start));
    }
    emit foldersChanged();
    m_soon.start();
}

void FolderCompare::setPaused(bool paused)
{
    if (paused == m_paused) return;
    m_paused = paused;
    emit pausedChanged();
    if (paused) m_walk.cancel();
    else m_soon.start();
}

void FolderCompare::refresh()
{
    for (Side &s : m_side) {
        if (!s.model) { s.path.clear(); s.entries.clear(); continue; }
        const QString path = s.model->path();
        // Just opened, and the server hasn't said yet what's in it
        if (s.model->reading()) { s.path.clear(); s.entries.clear(); continue; }
        // Searched: what was there before the search still counts
        if (!s.model->filter().isEmpty() && s.path == path) continue;
        s.path = s.model->filter().isEmpty() && path.startsWith('/') ? path : QString();
        s.hidden = s.model->showHidden();
        s.entries.clear();
        if (s.path.isEmpty()) continue;
        for (const FolderModel::Item &i : s.model->items()) s.entries.insert(i.path.section('/', -1), {i.isDir, i.isDir ? 0 : i.size, i.modified});
    }
    const QString between = m_side[0].path + QChar(0) + m_side[1].path;
    if (between != m_between) {
        m_between = between;
        m_folders.clear();
        m_before[0].clear();
        m_before[1].clear();
    }
    show();
    look();
}

void FolderCompare::show()
{
    QVariantMap marks[2];
    const Side &a = m_side[0], &b = m_side[1];
    // The same folder twice has nothing to tell
    if (!a.path.isEmpty() && !b.path.isEmpty() && a.path != b.path) {
        for (auto i = a.entries.cbegin(); i != a.entries.cend(); ++i) {
            const auto o = b.entries.constFind(i.key());
            // (hidden files shown on one side only: the other side doesn't say it has none)
            if (o == b.entries.constEnd()) {
                if (b.hidden || !i.key().startsWith('.')) marks[0].insert(i.key(), compare::word(Mark::Only));
                continue;
            }
            const Mark m = i->dir && o->dir ? m_folders.value(i.key(), Mark::None) : compare::files(*i, *o);
            if (m == Mark::None) continue;
            // A copy is running, and this one may be half there: it says what it did before, until it's the same
            if (m_paused && m != Mark::Same && m_before[0].contains(i.key())) {
                marks[0].insert(i.key(), m_before[0].value(i.key()));
                if (m_before[1].contains(i.key())) marks[1].insert(i.key(), m_before[1].value(i.key()));
                continue;
            }
            if (m_paused && m != Mark::Same && m_before[1].contains(i.key())) {
                marks[1].insert(i.key(), m_before[1].value(i.key()));
                continue;
            }
            marks[0].insert(i.key(), compare::word(m));
            marks[1].insert(i.key(), compare::word(compare::turned(m)));
        }
        for (auto i = b.entries.cbegin(); i != b.entries.cend(); ++i)
            if (!a.entries.contains(i.key()) && (a.hidden || !i.key().startsWith('.'))) marks[1].insert(i.key(), compare::word(Mark::Only));
    }
    m_before[0] = marks[0];
    m_before[1] = marks[1];
    if (marks[0] == m_marks[0] && marks[1] == m_marks[1]) return;
    m_marks[0] = marks[0];
    m_marks[1] = marks[1];
    emit marksChanged();
}

/** Through the folders that are on both sides */
void FolderCompare::look()
{
    m_again = false;
    if (m_walk.isRunning()) {
        m_walk.cancel();
        m_again = true;   // (when that one has stopped)
        return;
    }
    const Side &a = m_side[0], &b = m_side[1];
    if (m_paused || a.path.isEmpty() || b.path.isEmpty() || a.path == b.path) return;
    // Not in a cloud drive: every folder would be a question to the service
    const QString clouds = QDir::homePath() + QStringLiteral("/Clouds/");
    if (a.path.startsWith(clouds) || b.path.startsWith(clouds)) return;
    QStringList names;
    for (auto i = a.entries.cbegin(); i != a.entries.cend(); ++i) {
        const auto o = b.entries.constFind(i.key());
        if (i->dir && o != b.entries.constEnd() && o->dir) names << i.key();
    }
    if (names.isEmpty()) return;
    names.sort();
    const QString here = a.path, there = b.path;
    m_walk.setFuture(QtConcurrent::run([names, here, there](QPromise<Found> &promise) {
        QElapsedTimer clock;
        clock.start();
        const auto stop = [&promise] { return promise.isCanceled(); };
        for (const QString &n : names) {
            if (stop() || clock.elapsed() > kAllFolders) return;
            const QString x = QDir(here).filePath(n), y = QDir(there).filePath(n);
            // (a link to a folder, or one inside the other, isn't followed)
            if (QFileInfo(x).isSymLink() || QFileInfo(y).isSymLink() || here.startsWith(y + "/") || there.startsWith(x + "/") || here == y || there == x) continue;
            const Mark m = compare::trees(x, y, stop);
            if (stop()) return;
            promise.addResult(Found(n, m));
        }
    }));
}
