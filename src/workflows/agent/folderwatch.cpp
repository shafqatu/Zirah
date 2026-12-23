#include "folderwatch.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#ifdef Q_OS_LINUX
#include <sys/inotify.h>
#include <unistd.h>
#endif

namespace wf
{
namespace
{
constexpr int kMostDirs = 2000;      // folders watched for one starter
constexpr int kMostFiles = 20000;    // files remembered for one starter

bool fits(const QString &name, const QStringList &patterns)
{
    if (patterns.isEmpty()) return true;
    for (const QString &p : patterns) {
        const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(p, QRegularExpression::UnanchoredWildcardConversion).prepend(u'^').append(u'$'),
                                    QRegularExpression::CaseInsensitiveOption);
        if (re.match(name).hasMatch()) return true;
    }
    return false;
}
} // namespace

bool FolderWatch::skipped(const QString &name, bool isDir)
{
    if (name.startsWith(u'.') || name.endsWith(u'~')) return true;
    if (isDir) {
        static const QSet<QString> tools{"node_modules", "__pycache__", "venv", "target", "build", "dist", "out", "_build", "Pods", "DerivedData", "vendor"};
        return tools.contains(name);
    }
    static const QStringList unfinished{".part", ".partial", ".crdownload", ".download", ".tmp", ".swp", ".swx", ".lock", ".kate-swp"};
    for (const QString &s : unfinished)
        if (name.endsWith(s, Qt::CaseInsensitive)) return true;
    return false;
}

FolderWatch::FolderWatch(const QString &stateFile, QObject *parent) : QObject(parent), m_stateFile(stateFile)
{
#ifdef Q_OS_LINUX
    m_fd = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_fd >= 0) {
        m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, &FolderWatch::onEvents);
    }
#endif
    if (m_fd < 0) {
        m_qt = new QFileSystemWatcher(this);
        connect(m_qt, &QFileSystemWatcher::directoryChanged, this, &FolderWatch::touched);
    }
    m_saveLater.setSingleShot(true);
    m_saveLater.setInterval(3000);
    connect(&m_saveLater, &QTimer::timeout, this, &FolderWatch::save);
}

FolderWatch::~FolderWatch()
{
    save();
#ifdef Q_OS_LINUX
    if (m_fd >= 0) ::close(m_fd);
#endif
}

int FolderWatch::watchedFolders() const
{
    int n = 0;
    for (const Watch &w : m_watch) n += int(w.dirs.size());
    return n;
}

QHash<QString, FolderWatch::Seen> FolderWatch::scan(const Watch &w, QStringList *dirs, bool *capped) const
{
    QHash<QString, Seen> out;
    const QString root = w.spec.dir;
    dirs->append(root);
    *capped = false;
    QStringList todo{root};
    while (!todo.isEmpty()) {
        const QString d = todo.takeFirst();
        const QFileInfoList list = QDir(d).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const QFileInfo &fi : list) {
            if (skipped(fi.fileName(), fi.isDir())) continue;
            if (fi.isDir()) {
                if (!w.spec.sub) continue;
                if (dirs->size() >= kMostDirs) { *capped = true; continue; }
                dirs->append(fi.absoluteFilePath());
                todo.append(fi.absoluteFilePath());
                continue;
            }
            if (!fits(fi.fileName(), w.spec.patterns)) continue;
            if (out.size() >= kMostFiles) { *capped = true; break; }
            out.insert(fi.absoluteFilePath().mid(root.size() + 1), {fi.lastModified().toMSecsSinceEpoch(), fi.size()});
        }
    }
    return out;
}

void FolderWatch::setSpecs(const QList<FolderSpec> &specs)
{
    QSet<QString> wanted;
    const QHash<QString, QHash<QString, Seen>> earlier = m_watch.isEmpty() ? load() : QHash<QString, QHash<QString, Seen>>();
    for (const FolderSpec &s : specs) {
        if (!QFileInfo(s.dir).isDir()) continue;
        wanted.insert(s.key);
        auto it = m_watch.find(s.key);
        if (it != m_watch.end() && it->spec == s) continue;
        const bool same = it != m_watch.end() && it->spec.dir == s.dir && it->spec.sub == s.sub && it->spec.patterns == s.patterns;
        if (it == m_watch.end()) it = m_watch.insert(s.key, Watch());
        Watch &w = *it;
        w.spec = s;
        if (!w.quiet) {
            w.quiet = new QTimer(this);
            w.quiet->setSingleShot(true);
            connect(w.quiet, &QTimer::timeout, this, [this, key = s.key] { look(key, true); });
        }
        w.quiet->setInterval(qBound(500, s.quietMs, 10 * 60 * 1000));
        if (same) continue;
        QStringList dirs;
        const QHash<QString, Seen> now = scan(w, &dirs, &w.capped);
        watchDirs(w, dirs);
        // At login: what came while logged out is news; else what's there is taken as it is
        const QString memo = s.key + u'|' + s.dir;
        if (earlier.contains(memo)) {
            w.known = earlier.value(memo);
            w.quiet->start();
        } else {
            w.known = now;
        }
    }
    for (auto it = m_watch.begin(); it != m_watch.end();) {
        if (wanted.contains(it.key())) { ++it; continue; }
        unwatch(*it);
        delete it->quiet;
        it = m_watch.erase(it);
    }
    m_saveLater.start();
}

void FolderWatch::watchDirs(Watch &w, const QStringList &dirs)
{
    unwatch(w);
    w.dirs = dirs;
#ifdef Q_OS_LINUX
    if (m_fd >= 0) {
        for (const QString &d : dirs) {
            const int wd = ::inotify_add_watch(m_fd, QFile::encodeName(d).constData(),
                                               IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_ONLYDIR);
            if (wd < 0) continue;
            w.wds.insert(wd);
            m_wdDir.insert(wd, d);
        }
        return;
    }
#endif
    if (m_qt && !dirs.isEmpty()) m_qt->addPaths(dirs);
}

void FolderWatch::unwatch(Watch &w)
{
#ifdef Q_OS_LINUX
    // (one folder may be watched for several workflows: inotify gives them one wd)
    for (int wd : std::as_const(w.wds)) {
        bool shared = false;
        for (auto it = m_watch.cbegin(); it != m_watch.cend(); ++it)
            if (&*it != &w && it->wds.contains(wd)) shared = true;
        if (!shared && m_fd >= 0) {
            ::inotify_rm_watch(m_fd, wd);
            m_wdDir.remove(wd);
        }
    }
#endif
    if (m_qt && !w.dirs.isEmpty()) {
        QStringList drop;
        for (const QString &d : std::as_const(w.dirs)) {
            bool shared = false;
            for (auto it = m_watch.cbegin(); it != m_watch.cend(); ++it)
                if (&*it != &w && it->dirs.contains(d)) shared = true;
            if (!shared) drop.append(d);
        }
        if (!drop.isEmpty()) m_qt->removePaths(drop);
    }
    w.wds.clear();
    w.dirs.clear();
}

void FolderWatch::onEvents()
{
#ifdef Q_OS_LINUX
    alignas(struct inotify_event) char buf[16384];
    QSet<QString> dirs;
    for (;;) {
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n <= 0) break;
        for (char *p = buf; p < buf + n;) {
            const auto *e = reinterpret_cast<const struct inotify_event *>(p);
            p += sizeof(struct inotify_event) + e->len;
            if (e->mask & IN_Q_OVERFLOW) { for (const Watch &w : std::as_const(m_watch)) dirs.insert(w.spec.dir); continue; }
            const QString dir = m_wdDir.value(e->wd);
            if (dir.isEmpty()) continue;
            if (e->len) {
                const QString name = QFile::decodeName(e->name);
                // A download's .part being written isn't a change of yours
                if (skipped(name, e->mask & IN_ISDIR) && !(e->mask & (IN_MOVED_FROM | IN_DELETE))) continue;
            }
            dirs.insert(dir);
        }
    }
    for (const QString &d : std::as_const(dirs)) touched(d);
#endif
}

void FolderWatch::touched(const QString &dir)
{
    for (auto it = m_watch.begin(); it != m_watch.end(); ++it)
        if (it->dirs.contains(dir) && !it->paused) it->quiet->start();   // again from the start: the folder isn't quiet yet
}

void FolderWatch::pause(const QString &key, bool paused, const QStringList &own)
{
    auto it = m_watch.find(key);
    if (it == m_watch.end()) return;
    it->paused = paused;
    if (paused) { it->quiet->stop(); return; }
    const QString root = it->spec.dir + u'/';
    for (const QString &p : own) {
        if (!p.startsWith(root)) continue;
        const QFileInfo fi(p);
        if (fi.isFile()) it->known.insert(p.mid(root.size()), {fi.lastModified().toMSecsSinceEpoch(), fi.size()});
    }
    it->quiet->start();   // what else came meanwhile, once it's quiet
}

void FolderWatch::lookNow(const QString &key) { look(key, true); }

void FolderWatch::look(const QString &key, bool fire)
{
    auto it = m_watch.find(key);
    if (it == m_watch.end()) return;
    Watch &w = *it;
    QStringList dirs;
    bool capped = false;
    const QHash<QString, Seen> now = scan(w, &dirs, &capped);
    if (dirs != w.dirs) watchDirs(w, dirs);
    w.capped = capped;
    if (!fire || w.paused) {
        w.known = now;
        m_saveLater.start();
        return;
    }
    // Still being written (changed in the last moment): looked at again when it's quiet
    const qint64 justNow = QDateTime::currentMSecsSinceEpoch() - qMin(1500, w.quiet->interval());
    QStringList fresh, altered, gone;
    bool busy = false;
    for (auto n = now.cbegin(); n != now.cend(); ++n) {
        const auto k = w.known.constFind(n.key());
        const bool isNew = k == w.known.cend();
        if (!isNew && k->mtime == n->mtime && k->size == n->size) continue;
        if (n->mtime > justNow) { busy = true; continue; }
        (isNew ? fresh : altered).append(w.spec.dir + u'/' + n.key());
    }
    for (auto k = w.known.cbegin(); k != w.known.cend(); ++k)
        if (!now.contains(k.key())) gone.append(w.spec.dir + u'/' + k.key());
    // What's taken as seen: all but what's still being written
    QHash<QString, Seen> keep = now;
    if (busy) {
        for (auto n = now.cbegin(); n != now.cend(); ++n)
            if (n->mtime > justNow) {
                if (w.known.contains(n.key())) keep.insert(n.key(), w.known.value(n.key()));
                else keep.remove(n.key());
            }
        w.quiet->start();
    }
    w.known = keep;
    m_saveLater.start();
    const QString ev = w.spec.events;
    QStringList files;
    if (ev == QLatin1String("new") || ev == QLatin1String("both") || ev.isEmpty()) files += fresh;
    if (ev == QLatin1String("changed") || ev == QLatin1String("both")) files += altered;
    if (ev != QLatin1String("gone")) gone.clear();
    files.sort();
    gone.sort();
    if (files.isEmpty() && gone.isEmpty()) return;
    const QString event = !gone.isEmpty() ? QStringLiteral("gone") : altered.isEmpty() || ev == QLatin1String("new") ? QStringLiteral("new")
                        : fresh.isEmpty() || ev == QLatin1String("changed") ? QStringLiteral("changed") : QString();
    emit changed(key, files, gone, event);
}

void FolderWatch::save()
{
    QJsonObject all;
    for (auto it = m_watch.cbegin(); it != m_watch.cend(); ++it) {
        QJsonObject files;
        for (auto k = it->known.cbegin(); k != it->known.cend(); ++k) files.insert(k.key(), QJsonArray{double(k->mtime), double(k->size)});
        all.insert(it->spec.key + u'|' + it->spec.dir, files);
    }
    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    QSaveFile f(m_stateFile);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

QHash<QString, QHash<QString, FolderWatch::Seen>> FolderWatch::load() const
{
    QHash<QString, QHash<QString, Seen>> out;
    QFile f(m_stateFile);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = all.begin(); it != all.end(); ++it) {
        QHash<QString, Seen> files;
        const QJsonObject o = it.value().toObject();
        for (auto k = o.begin(); k != o.end(); ++k) {
            const QJsonArray a = k.value().toArray();
            files.insert(k.key(), {qint64(a.at(0).toDouble()), qint64(a.at(1).toDouble())});
        }
        out.insert(it.key(), files);
    }
    return out;
}
}
