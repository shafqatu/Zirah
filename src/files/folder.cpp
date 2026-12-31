#include "folder.h"
#include "netmounts.h"
// Cloud drives (src/clouds): Files builds this with ZIRAH_FILES_CLOUDS and
// links their client; other programs that build this model (the file picker
// portal, Pictures) don't, and treat everything under ~/Clouds as not on
// this computer (no previews, no states)
#ifdef ZIRAH_FILES_CLOUDS
#include "cloudsclient.h"
#include "cloudswire.h"
#endif
#include "recent.h"
#include "origin.h"

#include <sys/xattr.h>
#include <unistd.h>
#include "installedpackages.h"
#include "packageinfo.h"
#include "textfold.h"
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTextStream>
#include <QThreadPool>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <functional>

namespace
{
// Item counts are worked out for this many subfolders; past that, "Folder".
constexpr int kMaxCountedDirs = 300;
// Searching subfolders stops at this many results, folders looked in, or milliseconds.
constexpr int kMaxResults = 300;
constexpr int kMaxSearchedDirs = 20000;
constexpr int kMaxSearchMs = 4000;
// Pictures past this size get the kind's drawing, not a preview.
constexpr qint64 kMaxPictureBytes = 100ll * 1024 * 1024;

QString kindFor(const QMimeType &mime, bool isDir)
{
    if (isDir) return "folder";
    const QString name = mime.name();
    if (name.startsWith("image/")) return "image";
    static const QStringList packages{"application/vnd.debian.binary-package", "application/x-deb",
                                      "application/x-rpm", "application/x-redhat-package-manager",
                                      "application/vnd.appimage", "application/vnd.flatpak", "application/vnd.flatpak.ref",
                                      // Windows programs (they open in the Installer too; packagekind.h tells by their bytes)
                                      "application/x-msdownload", "application/x-ms-dos-executable",
                                      "application/vnd.microsoft.portable-executable", "application/x-dosexec",
                                      "application/x-ms-ne-executable", "application/x-msi", "application/x-ms-shortcut",
                                      "application/x-win-lnk", "application/x-bat", "application/bat", "application/msix",
                                      "application/appx"};
    if (packages.contains(name)) return "pkg";
    return "doc";
}

// The kinds of file Files can draw a preview of (src/files/thumbnails.cpp)
bool previewable(const QString &mime, qint64 size)
{
    static const QSet<QString> pictures = [] {
        QSet<QString> set;
        for (const QByteArray &m : QImageReader::supportedMimeTypes()) set.insert(QString::fromLatin1(m));
        // Kinds whose reader goes by another type name but reads their suffix (SGI's
        // .sgi is image/x-sgi; KDE's reader says image/x-rgb)
        QSet<QString> formats;
        for (const QByteArray &f : QImageReader::supportedImageFormats()) formats.insert(QString::fromLatin1(f));
        for (const QMimeType &t : QMimeDatabase().allMimeTypes()) {
            if (!t.name().startsWith(QLatin1String("image/")) || set.contains(t.name())) continue;
            for (const QString &s : t.suffixes())
                if (formats.contains(s.toLower())) { set.insert(t.name()); break; }
        }
        return set;
    }();
    // PDFs: drawn by Zirah's safe reader (pdfpreview.h)
    if (mime == QLatin1String("application/pdf")) return size > 0 && size <= 4 * kMaxPictureBytes;
    // Word, Excel, PowerPoint and OpenDocument files: their first page, from
    // Zirah Office's sealed reader (src/common/officepeek.h)
    static const QSet<QString> office{
        "application/vnd.openxmlformats-officedocument.wordprocessingml.document", "application/vnd.ms-word.document.macroEnabled.12",
        "application/vnd.openxmlformats-officedocument.wordprocessingml.template", "application/msword", "application/rtf", "text/rtf",
        "application/vnd.oasis.opendocument.text", "application/vnd.oasis.opendocument.text-template",
        "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "application/vnd.ms-excel.sheet.macroEnabled.12",
        "application/vnd.openxmlformats-officedocument.spreadsheetml.template", "application/vnd.ms-excel",
        "application/vnd.oasis.opendocument.spreadsheet", "application/vnd.oasis.opendocument.spreadsheet-template",
        "application/vnd.openxmlformats-officedocument.presentationml.presentation", "application/vnd.ms-powerpoint.presentation.macroEnabled.12",
        "application/vnd.openxmlformats-officedocument.presentationml.slideshow", "application/vnd.openxmlformats-officedocument.presentationml.template",
        "application/vnd.ms-powerpoint", "application/vnd.oasis.opendocument.presentation", "application/vnd.oasis.opendocument.presentation-template"};
    if (office.contains(mime)) return size > 0 && size <= (qint64(300) << 20);
    // Videos: a picture from inside, by Zirah Video's walled thumbnailer
    if (mime.startsWith(QLatin1String("video/"))) return size > 0;
    return size > 0 && size <= kMaxPictureBytes && pictures.contains(mime);
}

// Packages are read two at a time, off the window's thread
QThreadPool *readers()
{
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(2);
        return p;
    }();
    return pool;
}

// Folders on servers: not among the others' work, as a server that went away
// may hold a thread for a while (and nobody waits for them at the end)
QThreadPool *listers()
{
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(6);
        return p;
    }();
    return pool;
}

// Keys of one [Desktop Entry]
QHash<QString, QString> desktopEntry(const QString &file)
{
    QHash<QString, QString> kv;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 256 * 1024) return kv;
    QTextStream in(&f);
    bool inside = false;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith('[')) { inside = line == "[Desktop Entry]"; continue; }
        if (!inside || line.isEmpty() || line.startsWith('#')) continue;
        const int eq = line.indexOf('=');
        if (eq > 0) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

QString localized(const QHash<QString, QString> &kv, const QString &key)
{
    const QString lang = QLocale::system().name(), shortLang = lang.section('_', 0, 0);
    for (const QString &k : {key + "[" + lang + "]", key + "[" + shortLang + "]", key})
        if (kv.contains(k) && !kv.value(k).isEmpty()) return kv.value(k);
    return {};
}

// What Zirah keeps out of the launcher (as the shell does)
QSet<QString> hiddenApps()
{
    QSet<QString> ids;
    for (const QString &path : {QString("/usr/share/zirah/hidden-apps"),
                                QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/zirah/hidden-apps"}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        for (const QString &line : QString::fromUtf8(f.readAll()).split('\n'))
            if (!line.trimmed().isEmpty() && !line.trimmed().startsWith('#')) ids.insert(line.trimmed());
    }
    return ids;
}

QString themeIcon(const QString &icon)
{
    return "image://themeicon/" + QString::fromUtf8(QUrl::toPercentEncoding(icon.isEmpty() ? QString("application-x-executable") : icon, "/"));
}

// Looks through the subfolders of @root (nearest first) for names containing
// @needle; the root's own entries are listed by the model already. Off the
// window's thread; stops early when cancelled or past the limits.
// A name the search box's words are in, as search compares text: no capitals
// or accents, Arabic and Urdu letter forms alike (ك ک, ي ی, ه ہ), vowel marks
// left out (src/common/textfold.h)
bool nameMatches(const QString &name, const QString &filter)
{
    return zirah::fold(name).contains(zirah::fold(filter));
}

QStringList searchTree(const QString &root, const QString &needle, bool hidden, std::shared_ptr<std::atomic_bool> cancel)
{
    static const QSet<QString> pseudo{"/proc", "/sys", "/dev", "/run"};
    const QString folded = zirah::fold(needle);   // as search compares names (textfold.h)
    QStringList found, queue{root};
    QElapsedTimer clock;
    clock.start();
    const QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System | (hidden ? QDir::Hidden : QDir::Filters());
    for (int head = 0; head < queue.size() && head < kMaxSearchedDirs; ++head) {
        if (cancel->load() || found.size() >= kMaxResults || clock.elapsed() > kMaxSearchMs) break;
        const QString dir = queue.at(head);
        QDirIterator it(dir, filters);
        while (it.hasNext()) {
            const QString p = it.next();
            const QFileInfo fi = it.fileInfo();
            if (head > 0 && zirah::fold(fi.fileName()).contains(folded)) {
                found << p;
                if (found.size() >= kMaxResults) break;
            }
            if (fi.isDir() && !fi.isSymLink() && !pseudo.contains(p)) queue << p;
        }
    }
    return found;
}
}

FolderModel::FolderModel(QObject *parent) : QAbstractListModel(parent)
{
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(200);
    connect(&m_refresh, &QTimer::timeout, this, &FolderModel::refreshSoon);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_refresh, qOverload<>(&QTimer::start));
    // Cloud drives: the service says what changed (uploads, kept folders) and
    // refreshes listings from the service; changes made elsewhere aren't
    // seen by the folder watcher, so the folder is listed again now and then
    m_cloudTimer.setInterval(15000);
    connect(&m_cloudTimer, &QTimer::timeout, this, &FolderModel::refresh);
#ifdef ZIRAH_FILES_CLOUDS
    if (CloudsClient *c = CloudsClient::instance())
        connect(c, &CloudsClient::changed, this, [this] { if (m_inCloud) updateCloudStates(); });
#endif
}

FolderModel::~FolderModel()
{
    stopDeepSearch();
}

QString FolderModel::trashFilesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash/files";
}

QString FolderModel::sizeText(qint64 bytes)
{
    if (bytes < 0) return {};
    if (bytes < 1000) return bytes == 1 ? tr("1 byte") : tr("%1 bytes").arg(bytes);
    static const char *units[] = {"kB", "MB", "GB", "TB", "PB"};
    double v = double(bytes);
    int unit = -1;
    while (v >= 999.5 && unit < 4) {
        v /= 1000;
        ++unit;
    }
    return QStringLiteral("%1 %2").arg(QLocale().toString(v, 'f', v < 9.95 ? 1 : 0), QLatin1String(units[unit]));
}

QString FolderModel::whenText(const QDateTime &when)
{
    if (!when.isValid()) return {};
    const QDate today = QDate::currentDate();
    const QLocale locale;
    const QString time = when.toString("HH:mm");
    if (when.date() == today) return tr("Today %1").arg(time);
    if (when.date() == today.addDays(-1)) return tr("Yesterday %1").arg(time);
    if (when.date().year() == today.year()) return locale.toString(when.date(), "d MMM") + " " + time;
    return locale.toString(when.date(), "d MMM yyyy");
}

QVariantMap FolderModel::lookOf(const QString &path, bool folder, qint64 size)
{
    static QMimeDatabase mimes;
    const QMimeType mime = folder ? QMimeType() : mimes.mimeTypeForFile(path, QMimeDatabase::MatchExtension);
    const QString kind = kindFor(mime, folder);
    return {{"kind", kind == QLatin1String("pkg") ? QStringLiteral("doc") : kind},
            {"thumb", !folder && QFileInfo(path).isReadable() && previewable(mime.name(), size)}};
}

int FolderModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant FolderModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size()) return {};
    const Item &it = m_items.at(index.row());
    switch (role) {
    case NameRole: return it.name;
    case PathRole: return it.path;
    case IsDirRole: return it.isDir;
    case KindRole: return it.kind;
    case SubRole: return it.sub;
    case HiddenRole: return it.hidden;
    case IconRole: return it.icon;
    case AppIdRole: return it.appId;
    case BadgeRole: return it.badge;
    case FadedRole: return it.faded;
    case SizeRole: return double(it.size);
    case ModifiedRole: return double(it.modified);
    case KindLabelRole: return it.kindLabel;
    case SizeTextRole:
        if (it.kind == "app") return QString();
        if (it.isDir) return it.size < 0 ? QStringLiteral("—") : (it.size == 0 ? tr("Empty") : (it.size == 1 ? tr("1 item") : tr("%1 items").arg(QLocale().toString(it.size))));
        return sizeText(it.size);
    case ModifiedTextRole: return it.modified > 0 ? whenText(QDateTime::fromMSecsSinceEpoch(it.modified)) : QString();
    case ThumbRole: return it.thumb;
    case WhereRole: return it.where;
    case TagsRole: return it.tags;
    case MimeRole: return it.mime;
    case CloudRole: return it.cloud;
    case WebRole: return it.web;
    default: return {};
    }
}

QHash<int, QByteArray> FolderModel::roleNames() const
{
    return {{NameRole, "name"}, {PathRole, "path"}, {IsDirRole, "isDir"},
            {KindRole, "kind"}, {SubRole, "sub"}, {HiddenRole, "hidden"},
            {IconRole, "icon"}, {AppIdRole, "appId"}, {BadgeRole, "badge"}, {FadedRole, "faded"},
            {SizeRole, "size"}, {ModifiedRole, "modified"}, {KindLabelRole, "kindLabel"}, {SizeTextRole, "sizeText"},
            {ModifiedTextRole, "modifiedText"}, {ThumbRole, "thumb"}, {WhereRole, "where"}, {MimeRole, "mime"}, {TagsRole, "tags"},
            {CloudRole, "cloud"}, {WebRole, "web"}};
}

void FolderModel::setPath(const QString &path)
{
    go(path, true);
}

bool FolderModel::go(const QString &path, bool record)
{
    if (path == QLatin1String(kAppsPath) || path == QLatin1String(kRecentPath) || path == QLatin1String(kNetworkPath)) {
        if (m_path == path) {
            refresh();
            return true;
        }
        if (record && !m_path.isEmpty()) {
            m_back.append(m_path);
            m_forward.clear();
        }
        if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
        m_path = path;
        m_inCloud = m_onServer = false;
        ++m_awaySerial;
        m_away = 0;
        setFresh(false);
        m_cloudTimer.stop();
        if (isApps()) watchApps();
        setError({});
        emit pathChanged();
        if (!m_filter.isEmpty()) {
            m_filter.clear();
            emit filterChanged();
        }
        refresh();
        return true;
    }
    const QFileInfo info(path);
    const QString clean = info.canonicalFilePath().isEmpty() ? QDir::cleanPath(path) : info.canonicalFilePath();
    if (!info.isDir()) {
        setError(tr("That folder isn't there any more."));
        return false;
    }
    if (!info.isReadable() || !info.isExecutable()) {
        setError(tr("You don't have permission to open “%1”.").arg(info.fileName().isEmpty() ? clean : info.fileName()));
        return false;
    }
    if (clean == m_path) {
        update();
        return true;
    }
    if (record && !m_path.isEmpty()) {
        m_back.append(m_path);
        m_forward.clear();
    }
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    m_path = clean;
    m_watcher.addPath(m_path);
    m_onServer = netmounts::at(m_path).has_value();
    ++m_awaySerial;            // (what was being read was another folder)
    m_away = 0;
    const bool later = m_onServer && m_unhurried;
    setFresh(later);
    if (later) {               // ...so nothing of it stays to be clicked
        stopDeepSearch();
        m_local.clear();
        m_deep.clear();
        setItems({});
    }
    m_inCloud = m_path.startsWith(QDir::homePath() + QStringLiteral("/Clouds/"));
    if (m_inCloud) {
        m_cloudTimer.start();
#ifdef ZIRAH_FILES_CLOUDS
        // The service looks at the folder again now (and while Files shows it)
        if (CloudsClient *c = CloudsClient::instance()) c->ask(QStringLiteral("refresh"), QJsonObject{{"path", m_path}}, [](const QJsonObject &) {});
#endif
    } else m_cloudTimer.stop();
    setError({});
    emit pathChanged();
    if (!m_filter.isEmpty()) {
        m_filter.clear();
        emit filterChanged();
    }
    update();
    return true;
}

void FolderModel::back()
{
    while (!m_back.isEmpty()) {
        const QString target = m_back.takeLast();
        const QString current = m_path;
        if (go(target, false)) {
            m_forward.append(current);
            emit pathChanged();
            return;
        }
    }
}

QVariantMap FolderModel::saveState() const
{
    return {{"path", m_path}, {"back", m_back}, {"forward", m_forward}};
}

void FolderModel::restoreState(const QVariantMap &state)
{
    const QString path = state.value("path").toString();
    if (path.isEmpty()) return;
    if (!go(path, false)) go(QDir::homePath(), false);
    m_back = state.value("back").toStringList();
    m_forward = state.value("forward").toStringList();
    emit pathChanged();
}

void FolderModel::forward()
{
    while (!m_forward.isEmpty()) {
        const QString target = m_forward.takeLast();
        const QString current = m_path;
        if (go(target, false)) {
            m_back.append(current);
            emit pathChanged();
            return;
        }
    }
}

bool FolderModel::canGoUp() const
{
    return !m_path.isEmpty() && m_path != "/" && !isTrash() && !isApps() && !isRecent() && !isNetwork();
}

void FolderModel::up()
{
    if (canGoUp()) go(QFileInfo(m_path).path(), true);
}

bool FolderModel::isTrash() const
{
    return m_path == QDir::cleanPath(trashFilesPath());
}

QString FolderModel::title() const
{
    if (m_path.isEmpty()) return {};
    if (isApps()) return tr("Applications");
    if (isRecent()) return tr("Recent");
    if (isNetwork()) return tr("Network");
    if (m_path == QDir::homePath()) return tr("Home");
    if (m_path == "/") return tr("Computer");
    if (isTrash()) return tr("Trash");
    return QFileInfo(m_path).fileName();
}

void FolderModel::setShowHidden(bool show)
{
    if (show == m_showHidden) return;
    m_showHidden = show;
    emit showHiddenChanged();
    update();
}

void FolderModel::setFilter(const QString &filter)
{
    if (filter == m_filter) return;
    m_filter = filter;
    emit filterChanged();
    update();
}

void FolderModel::setSortKey(const QString &key)
{
    static const QStringList keys{"name", "size", "kind", "modified"};
    if (key == m_sortKey || !keys.contains(key)) return;
    m_sortKey = key;
    emit sortChanged();
    resort();
}

void FolderModel::setSortDescending(bool descending)
{
    if (descending == m_sortDescending) return;
    m_sortDescending = descending;
    emit sortChanged();
    resort();
}

void FolderModel::resort()
{
    // Same rows, in the new order
    QList<Item> items = m_items;
    sortItems(items);
    beginResetModel();
    m_items = items;
    m_rowOf.clear();
    for (int i = 0; i < m_items.size(); ++i) m_rowOf.insert(m_items.at(i).path, i);
    endResetModel();
    emit contentsChanged();
}

void FolderModel::sortItems(QList<Item> &items) const
{
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    const QString key = m_sortKey;
    const bool desc = m_sortDescending;
    std::stable_sort(items.begin(), items.end(), [&](const Item &a, const Item &b) {
        // Folders first, whatever the order
        if (a.isDir != b.isDir) return a.isDir;
        int c = 0;
        if (key == QLatin1String("size")) c = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
        else if (key == QLatin1String("kind")) c = collator.compare(a.kindLabel, b.kindLabel);
        else if (key == QLatin1String("modified")) c = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0);
        if (c == 0) {
            c = collator.compare(a.name, b.name);
            if (key == QLatin1String("name") && desc) c = -c;
            return c < 0;
        }
        return desc ? c > 0 : c < 0;
    });
}

FolderModel::Item FolderModel::describe(const QFileInfo &info, int &dirsCounted)
{
    return describe(info, dirsCounted, {m_showHidden, m_inCloud, isTrash(), this});
}

FolderModel::Item FolderModel::describe(const QFileInfo &info, int &dirsCounted, const View &view)
{
    static QMimeDatabase mimes;
    Item it;
    it.name = info.fileName();
    it.path = info.absoluteFilePath();
    it.isDir = info.isDir();
    it.hidden = info.isHidden();
    it.modified = info.lastModified().toMSecsSinceEpoch();
    const QMimeType mime = it.isDir ? QMimeType() : mimes.mimeTypeForFile(info, QMimeDatabase::MatchExtension);
    it.mime = mime.name();
    it.kind = kindFor(mime, it.isDir);
    it.size = it.isDir ? -1 : info.size();
    it.kindLabel = it.isDir ? tr("Folder") : (mime.isValid() && !mime.isDefault() ? mime.comment() : tr("Document"));
    // What else the disk keeps about it, asked once: only the names, so
    // whether it came from the internet costs nothing more
    const QByteArray file = QFile::encodeName(it.path);
    const QList<QByteArray> attributes = origin::names(file);
    it.web = !it.isDir && info.isFile() && origin::fromInternet(attributes);
    // Colour tags (user.xdg.tags), the ones Files knows, in their order
    if (attributes.contains("user.xdg.tags")) {
        static const QStringList colours{"red", "orange", "yellow", "green", "blue", "purple", "gray"};
        char buf[512];
        const ssize_t n = ::getxattr(file.constData(), "user.xdg.tags", buf, sizeof buf);
        if (n > 0) {
            const QStringList set = QString::fromUtf8(buf, int(n)).split(',', Qt::SkipEmptyParts);
            for (const QString &c : colours)
                if (set.contains(c)) it.tags << c;
        }
    }
    if (!it.kindLabel.isEmpty()) it.kindLabel[0] = it.kindLabel.at(0).toUpper();
    // A package is known by its first bytes: one with its extension but not
    // the contents (a broken download) stays a file, and a single-file app
    // without an extension is still a package
    if (!it.isDir && info.size() > 64 && !(view.inCloud && it.kind == "pkg")
        && (it.kind == "pkg" || (info.suffix().isEmpty() && info.isExecutable()))) {
        const QString pkg = zirah::packageKind(it.path);
        if (pkg.isEmpty()) {
            if (it.kind == "pkg") it.kind = "doc";
        } else if (view.model) {
            view.model->describePackage(it, it.path);
        } else {
            it.kind = "pkg";   // (readAway() has the rest; it's read here, for then)
            if (pkg != "deb" && !zirah::cachedPackageInfo(it.path).complete) zirah::readPackageInfo(it.path);
        }
    } else if (it.kind == "pkg") {
        it.kind = "doc";
    }
    if (it.kind != "pkg") it.thumb = !it.isDir && info.isReadable() && previewable(it.mime, it.size);
    // In a cloud drive: where it is; a file that isn't on this computer gets
    // no preview (that would fetch it), and folders aren't counted (each
    // would be a question to the service)
    if (view.inCloud) {
#ifdef ZIRAH_FILES_CLOUDS
        if (CloudsClient *c = CloudsClient::instance()) it.cloud = c->stateOf(it.path, it.size, it.isDir);
        else it.cloud = QStringLiteral("online");
        // "Changed in two places": bisync's two copies say whose they are
        if (!it.isDir) {
            const auto [original, n] = clouds::conflictOf(it.name);
            if (n == 1) it.kindLabel = tr("Your copy of “%1”").arg(original);
            else if (n == 2) it.kindLabel = tr("The service’s copy of “%1”").arg(original);
        }
#else
        if (!it.isDir) it.thumb = false;
#endif
        if (it.cloud == QLatin1String("online") || it.cloud == QLatin1String("fetching")) it.thumb = false;
        if (it.isDir) dirsCounted = kMaxCountedDirs;
    }

    const QLocale locale;
    if (it.isDir && dirsCounted++ < kMaxCountedDirs) {
        const QDir::Filters f = QDir::AllEntries | QDir::NoDotAndDotDot | (view.showHidden ? QDir::Hidden : QDir::Filters());
        it.size = QDir(it.path).entryList(f).size();
    }

    if (view.trash) {
        // Where it came from, from the matching .trashinfo
        const QString infoPath = QFileInfo(trashFilesPath()).path() + "/info/" + it.name + ".trashinfo";
        QSettings trashInfo(infoPath, QSettings::IniFormat);
        const QString from = QUrl::fromPercentEncoding(trashInfo.value("Trash Info/Path").toString().toUtf8());
        if (!from.isEmpty()) {
            if (it.kind != "pkg") it.name = QFileInfo(from).fileName();
            QString dir = QFileInfo(from).path();
            if (dir.startsWith(QDir::homePath())) dir.replace(0, QDir::homePath().size(), "~");
            it.sub = tr("From %1").arg(dir);
            // The Trash sorts and dates by when things were deleted
            const QDateTime deleted = QDateTime::fromString(trashInfo.value("Trash Info/DeletionDate").toString(), Qt::ISODate);
            if (deleted.isValid()) it.modified = deleted.toMSecsSinceEpoch();
            return it;
        }
    }

    if (it.isDir) {
        it.sub = it.size < 0 ? tr("Folder") : (it.size == 0 ? tr("Empty") : (it.size == 1 ? tr("1 item") : tr("%1 items").arg(locale.toString(it.size))));
    } else if (it.kind == "pkg") {
        // describePackage() said what it is
    } else {
        it.sub = sizeText(info.size());
    }
    // Locked: no one may read, change or run it. Downloads does this to a
    // file that isn't what its site described (its checksum didn't match)
    if (!it.isDir && info.isFile() && info.permissions() == QFileDevice::Permissions() && info.ownerId() == ::getuid()) {
        it.faded = true;
        it.thumb = false;
        it.sub = tr("Locked · %1").arg(sizeText(info.size()));
    }
    return it;
}

QString FolderModel::originOf(const QString &path) const
{
    // Where a file came from, as Downloads, a browser, Mail or Nearby Share
    // marked it: "From example.com · today 14:21 · SHA-256 matches",
    // "From Sam’s phone (Android) · today 21:14 · by Nearby Share"
    const origin::Facts f = origin::Facts::of(path);
    QStringList parts;
    QString by = f.by;
    if (f.nearby || f.remote) parts << (f.device.isEmpty() ? tr("From another computer") : tr("From %1").arg(f.device));
    else if (!f.mark.mailFrom.isEmpty()) parts << tr("From %1").arg(f.mark.mailFrom);
    else if (const QString site = f.mark.site(); !site.isEmpty()) {
        parts << tr("From %1").arg(site);
        if (by == QLatin1String("Downloads")) by.clear();   // (as it is for most of them)
    } else if (f.mark.known() && !by.isEmpty()) {
        parts << tr("Saved by %1").arg(by);
        by.clear();
    } else return {};
    const QDateTime when = f.mark.when.toLocalTime();
    if (when.isValid()) {
        const QDate today = QDate::currentDate();
        parts << (when.date() == today ? tr("today %1").arg(when.toString("HH:mm"))
                  : when.date() == today.addDays(-1) ? tr("yesterday %1").arg(when.toString("HH:mm"))
                  : QLocale().toString(when, QLocale::ShortFormat));
    }
    if (f.nearby) parts << tr("by Nearby Share");
    else if (f.remote) parts << tr("by Zirah Remote");
    else if (by == QLatin1String("Firefox")) parts << tr("by Firefox");
    // (or another app's big download Downloads listed and checked: an app in a Linux box, a store app)
    else if (!by.isEmpty()) parts << tr("by %1").arg(by);
    const QString algo = f.checksum.startsWith("sha512") ? QStringLiteral("SHA-512") : QStringLiteral("SHA-256");
    if (f.checksum.endsWith(" match")) parts << (f.nearby ? tr("SHA-256 matches") : tr("%1 matches", "a checksum").arg(algo));
    else if (f.checksum.endsWith(" kept")) parts << tr("%1 didn’t match, kept anyway").arg(algo);
    return parts.join(" · ");
}

void FolderModel::setItems(const QList<Item> &items)
{
    // Unchanged listings keep their delegates (and an open rename field).
    if (items != m_items) {
        beginResetModel();
        m_items = items;
        m_rowOf.clear();
        for (int i = 0; i < m_items.size(); ++i) m_rowOf.insert(m_items.at(i).path, i);
        endResetModel();
    }
}

void FolderModel::refresh()
{
    if (m_path.isEmpty()) return;
    if (isApps()) {
        stopDeepSearch();
        QList<Item> items;
        for (const Item &it : installedApps())
            if (m_filter.isEmpty() || nameMatches(it.name, m_filter)) items.append(it);
        sortItems(items);
        m_local = items;
        m_deep.clear();
        setItems(items);
        emit contentsChanged();
        return;
    }
    if (isNetwork()) {
        stopDeepSearch();
        m_local.clear();
        m_deep.clear();
        setItems({});
        emit contentsChanged();
        return;
    }
    if (isRecent()) {
        // Newest first (the order isn't the folder's sort); each says where it is
        stopDeepSearch();
        QList<Item> items;
        int dirsCounted = 0;
        const QString home = QDir::homePath() + "/";
        for (const QString &p : recent::files(100)) {
            const QFileInfo info(p);
            if (!m_filter.isEmpty() && !nameMatches(info.fileName(), m_filter)) continue;
            Item it = describe(info, dirsCounted);
            QString where = info.path();
            it.where = where.startsWith(home) ? where.mid(home.size()) : where;
            if (it.where.isEmpty() || where + "/" == home) it.where = tr("Home");
            items.append(it);
        }
        m_local = items;
        m_deep.clear();
        setItems(items);
        emit contentsChanged();
        return;
    }
    show(list(m_path, m_filter, {m_showHidden, m_inCloud, isTrash(), this}));
}

QList<FolderModel::Item> FolderModel::list(const QString &path, const QString &filter, const View &view)
{
    QDir dir(path);
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
    if (view.showHidden) filters |= QDir::Hidden;
    const QFileInfoList entries = dir.entryInfoList(filters, QDir::NoSort);

    static QMimeDatabase mimes;
    QList<Item> items;
    int dirsCounted = 0;
    for (const QFileInfo &info : entries) {
        if (!filter.isEmpty() && !nameMatches(info.fileName(), filter)) {
            // A software package matches by the app's name too (it shows that, not the file's)
            if (info.isDir()) continue;
            const bool maybePackage = kindFor(mimes.mimeTypeForFile(info, QMimeDatabase::MatchExtension), false) == "pkg"
                                   || (info.suffix().isEmpty() && info.isExecutable());
            if (!maybePackage) continue;
        }
        Item it = describe(info, dirsCounted, view);
        if (!filter.isEmpty() && !nameMatches(it.name, filter)
            && !nameMatches(info.fileName(), filter))
            continue;
        items.append(it);
    }
    return items;
}

void FolderModel::show(QList<Item> items)
{
    sortItems(items);
    setFresh(false);

    m_local = items;
    if (m_filter.isEmpty() || isTrash()) {
        stopDeepSearch();
        m_deep.clear();
        setItems(items);
    } else {
        // The folder's own matches now; the subfolders' follow when found.
        // Those already shown stay (while they still match) until the new search replaces them.
        QList<Item> deep;
        for (const Item &it : std::as_const(m_deep))
            if (nameMatches(QFileInfo(it.path).fileName(), m_filter)) deep.append(it);
        m_deep = deep;
        QList<Item> all = m_local + m_deep;
        sortItems(all);
        setItems(all);
        startDeepSearch();
    }
    emit contentsChanged();
}

// ---- a folder on a server, read in the background ----

void FolderModel::setFresh(bool fresh)
{
    if (fresh == m_fresh) return;
    m_fresh = fresh;
    emit readingChanged();
}

void FolderModel::update()
{
    if (m_unhurried) refreshSoon();
    else refresh();
}

void FolderModel::refreshSoon()
{
    if (m_onServer) readAway();
    else refresh();
}

void FolderModel::readAway()
{
    // One at a time: a folder something is copied into changes all the while
    if (m_away > 0) { m_awayAgain = true; return; }
    ++m_away;
    m_awayAgain = false;
    const int serial = m_awaySerial;
    const QString path = m_path, filter = m_filter;
    const View view{m_showHidden, false, false, nullptr};
    auto *watcher = new QFutureWatcher<Listing>(this);
    connect(watcher, &QFutureWatcher<Listing>::finished, this, [this, watcher, serial, path, filter, view] {
        watcher->deleteLater();
        if (serial != m_awaySerial) return;   // (another folder since)
        --m_away;
        const bool again = m_awayAgain || filter != m_filter || view.showHidden != m_showHidden;
        if (filter == m_filter && view.showHidden == m_showHidden) {
            Listing l = watcher->result();
            for (Item &it : l.items)
                if (it.kind == QLatin1String("pkg")) describePackage(it, it.path);
            if (l.freeText != m_freeText) { m_freeText = l.freeText; emit freeChanged(); }
            show(l.items);
        }
        if (again) m_refresh.start();
    });
    watcher->setFuture(QtConcurrent::run(listers(), [path, filter, view] {
        Listing l;
        l.items = list(path, filter, view);
        const QStorageInfo room(path);
        if (room.isValid() && room.bytesTotal() > 0) {
            const qint64 left = room.bytesAvailable();   // (rounded, so it doesn't change all the time; not when there's little)
            l.freeText = sizeText(left < 200'000'000 ? left : qRound64(double(left) / 1e7) * 10'000'000);
        }
        return l;
    }));
}

void FolderModel::setSearching(bool on)
{
    if (on == m_searching) return;
    m_searching = on;
    emit searchingChanged();
}

void FolderModel::stopDeepSearch()
{
    ++m_searchGeneration;
    if (m_searchCancel) m_searchCancel->store(true);
    m_searchCancel.reset();
    setSearching(false);
}

void FolderModel::startDeepSearch()
{
    stopDeepSearch();
    const int generation = m_searchGeneration;
    m_searchCancel = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, generation] {
        watcher->deleteLater();
        if (generation != m_searchGeneration) return;   // a newer search, or none
        setSearching(false);
        QList<Item> deep;
        int dirsCounted = 0;
        const QString root = m_path == "/" ? QString("/") : m_path + "/";
        for (const QString &p : watcher->result()) {
            Item it = describe(QFileInfo(p), dirsCounted);
            QString where = QFileInfo(p).path();
            if (where.startsWith(root)) where = where.mid(root.size());
            it.where = where;
            deep.append(it);
        }
        if (deep == m_deep) return;
        m_deep = deep;
        QList<Item> all = m_local + m_deep;
        sortItems(all);
        setItems(all);
        emit contentsChanged();
    });
    setSearching(true);
    watcher->setFuture(QtConcurrent::run(searchTree, m_path, m_filter, m_showHidden, m_searchCancel));
}

QString FolderModel::statusText() const
{
    const QLocale locale;
    if (isApps()) {
        QString apps = m_items.size() == 1 ? tr("1 app") : tr("%1 apps").arg(locale.toString(m_items.size()));
        if (!m_filter.isEmpty()) return tr("%1 matching “%2”").arg(apps, m_filter);
        return tr("%1 · drag one to the Trash to uninstall it").arg(apps);
    }
    QString items = m_items.size() == 1 ? tr("1 item") : tr("%1 items").arg(locale.toString(m_items.size()));
    if (!m_filter.isEmpty()) items = tr("%1 matching “%2”").arg(items, m_filter);
    return items;
}

int FolderModel::folderCount() const
{
    int n = 0;
    for (const Item &it : m_items)
        if (it.isDir) ++n;
    return n;
}

int FolderModel::webCount() const
{
    return int(std::count_if(m_items.cbegin(), m_items.cend(), [](const Item &it) { return it.web; }));
}

void FolderModel::setError(const QString &error)
{
    if (error == m_error) return;
    m_error = error;
    emit errorChanged();
}

int FolderModel::indexOfName(const QString &name) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (QFileInfo(m_items.at(i).path).fileName() == name) return i;
    return -1;
}

int FolderModel::indexOfPath(const QString &path) const
{
    return m_rowOf.value(path, -1);
}

QString FolderModel::pathAt(int row) const
{
    return row >= 0 && row < m_items.size() ? m_items.at(row).path : QString();
}

bool FolderModel::isDirAt(int row) const
{
    return row >= 0 && row < m_items.size() && m_items.at(row).isDir;
}

QString FolderModel::appIdAt(int row) const
{
    return row >= 0 && row < m_items.size() ? m_items.at(row).appId : QString();
}

QString FolderModel::nameAt(int row) const
{
    return row >= 0 && row < m_items.size() ? m_items.at(row).name : QString();
}

QVariantMap FolderModel::itemAt(int row) const
{
    QVariantMap out;
    if (row < 0 || row >= m_items.size()) return out;
    const QHash<int, QByteArray> roles = roleNames();
    for (auto r = roles.cbegin(); r != roles.cend(); ++r) out.insert(QString::fromLatin1(r.value()), data(index(row), r.key()));
    out.insert("row", row);
    return out;
}

QVariantMap FolderModel::measure(const QStringList &paths) const
{
    qint64 bytes = 0;
    int files = 0, folders = 0;
    for (const QString &p : paths) {
        const int row = m_rowOf.value(p, -1);
        if (row >= 0) {
            const Item &it = m_items.at(row);
            if (it.isDir) ++folders;
            else { ++files; bytes += qMax<qint64>(0, it.size); }
            continue;
        }
        const QFileInfo fi(p);
        if (fi.isDir()) ++folders;
        else { ++files; bytes += fi.size(); }
    }
    return {{"bytes", double(bytes)}, {"files", files}, {"folders", folders}, {"sizeText", sizeText(bytes)}};
}

int FolderModel::find(const QString &prefix, int from) const
{
    if (prefix.isEmpty() || m_items.isEmpty()) return -1;
    const int n = m_items.size();
    for (int k = 0; k < n; ++k) {
        const int i = (qMax(0, from) + k) % n;
        if (m_items.at(i).name.startsWith(prefix, Qt::CaseInsensitive)) return i;
    }
    return -1;
}

// ---- software packages --------------------------------------------------------------
void FolderModel::describePackage(Item &it, const QString &path)
{
    const QFileInfo fi(path);
    // Only Debian packages take long to read (their files are unpacked to
    // find the app); the others are read here and now
    zirah::PackageInfo p = zirah::cachedPackageInfo(path);
    if (!p.complete && p.kind != "deb") p = zirah::readPackageInfo(path);
    it.kind = "pkg";
    it.badge = true;
    it.thumb = false;
    it.kindLabel = tr("Software package");
    it.name = p.name.isEmpty() ? zirah::guessAppName(fi.fileName()) : p.name;
    it.icon = p.iconPath.isEmpty() ? themeIcon({}) : QUrl::fromLocalFile(p.iconPath).toString();
    it.sub = tr("Software package · %1").arg(zirah::packageSizeText(fi.size()));
    // Windows programs say which they are: a program, an installer, a shortcut
    if (p.kind == "windows") {
        const QString kind = p.windows.value("kind").toString(), installer = p.windows.value("installer").toString();
        static const QStringList engines{"inno", "nsis", "msi", "installshield", "squirrel", "wix", "7zip"};
        it.kindLabel = kind == "lnk" ? tr("Windows shortcut")
                     : kind == "msix" ? tr("Microsoft Store package")
                     : engines.contains(installer) || (installer == "unknown" && p.windows.value("setupLike").toBool()) ? tr("Windows installer")
                     : tr("Windows program");
        it.sub = tr("%1 · %2").arg(it.kindLabel, zirah::packageSizeText(fi.size()));
    }
    // Installed already: shown faded, no longer needed (Zirah offers to Trash it a day later)
    if (zirah::wasInstalled(path)) {
        it.faded = true;
        it.sub = p.kind == "windows" ? tr("Installed · %1 · %2").arg(it.kindLabel, zirah::packageSizeText(fi.size()))
                                     : tr("Installed · software package · %1").arg(zirah::packageSizeText(fi.size()));
    }
    if (p.complete || p.kind != "deb") return;
    // Read what's inside once per version of the file; a download still
    // arriving changes, and is read again
    const QString key = path + '|' + QString::number(fi.lastModified().toMSecsSinceEpoch()) + '|' + QString::number(fi.size());
    if (m_reading.contains(key)) return;
    m_reading.insert(key);
    auto *watcher = new QFutureWatcher<zirah::PackageInfo>(this);
    connect(watcher, &QFutureWatcher<zirah::PackageInfo>::finished, this, [this, watcher, path] {
        watcher->deleteLater();
        const int row = m_rowOf.value(path, -1);
        if (row < 0 || row >= m_items.size() || m_items.at(row).path != path) return;
        Item updated = m_items.at(row);
        describePackage(updated, path);
        if (!m_filter.isEmpty() && !nameMatches(updated.name, m_filter)) {
            m_refresh.start();
        } else if (!(updated == m_items.at(row))) {
            m_items[row] = updated;
            emit dataChanged(index(row), index(row));
        }
    });
    watcher->setFuture(QtConcurrent::run(readers(), zirah::readPackageInfo, path));
}

// ---- Applications ----------------------------------------------------------------------
void FolderModel::watchApps()
{
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation))
        if (QFileInfo(dir).isDir()) m_watcher.addPath(dir);
}

QList<FolderModel::Item> FolderModel::installedApps() const
{
    static const QSet<QString> hidden = hiddenApps();
    // Apps added after the system was put together show "installed today"
    // (status-change times: copying the system to a disk renews them all alike)
    const QDateTime built = QFileInfo("/usr/share/zirah/base-packages").metadataChangeTime();
    const QDate today = QDate::currentDate();
    QHash<QString, Item> byId;
    std::function<void(const QString &, const QString &)> scan = [&](const QString &dir, const QString &prefix) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (fi.isDir()) { scan(fi.filePath(), prefix + fi.fileName() + "-"); continue; }
            if (fi.suffix() != "desktop") continue;
            const QString id = prefix + fi.completeBaseName();
            if (byId.contains(id)) continue;   // earlier folders win (yours over the system's)
            const QHash<QString, QString> kv = desktopEntry(fi.filePath());
            Item it;
            it.appId = id;
            it.path = fi.absoluteFilePath();
            it.kind = "app";
            byId.insert(id, it);   // hidden ones too, so they hide the system's copy
            if (kv.value("Type", "Application") != "Application" || kv.value("NoDisplay") == "true" || kv.value("Hidden") == "true"
                || hidden.contains(id))
                continue;
            if (kv.contains("OnlyShowIn") && !kv.value("OnlyShowIn").split(';', Qt::SkipEmptyParts).contains("Zirah")) continue;
            if (kv.value("NotShowIn").split(';', Qt::SkipEmptyParts).contains("Zirah")) continue;
            if (kv.contains("TryExec")) {
                const QString t = kv.value("TryExec");
                if (QStandardPaths::findExecutable(t).isEmpty() && !QFileInfo::exists(t)) continue;
            }
            it.name = localized(kv, "Name");
            if (it.name.isEmpty() || kv.value("Exec").isEmpty()) continue;
            it.icon = themeIcon(kv.value("Icon"));
            const QDateTime changed = fi.metadataChangeTime();
            const bool fresh = changed.date() == today && (!built.isValid() || changed > built.addSecs(3600));
            it.sub = fresh ? tr("App · installed today") : tr("App");
            it.kindLabel = localized(kv, "GenericName");
            if (it.kindLabel.isEmpty()) it.kindLabel = tr("App");
            it.mime = localized(kv, "Comment");   // shown in the details pane
            it.modified = changed.toMSecsSinceEpoch();
            it.hidden = false;
            byId.insert(id, it);
        }
    };
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) scan(dir, {});
    QList<Item> items;
    for (const Item &it : std::as_const(byId))
        if (!it.name.isEmpty()) items.append(it);
    return items;
}

void FolderModel::updateCloudStates()
{
#ifndef ZIRAH_FILES_CLOUDS
    return;
#else
    CloudsClient *c = CloudsClient::instance();
    if (!c) return;
    for (int i = 0; i < m_items.size(); ++i) {
        Item &it = m_items[i];
        const QString state = c->stateOf(it.path, it.size, it.isDir);
        if (state == it.cloud) continue;
        it.cloud = state;
        if (state == QLatin1String("online") || state == QLatin1String("fetching")) it.thumb = false;
        const QModelIndex at = index(i);
        emit dataChanged(at, at, {CloudRole, ThumbRole});
    }
#endif
}
