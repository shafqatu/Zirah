#include "booklibrary.h"
#include "bookdocument.h"
#include "client.h"

#include <QCborArray>
#include <QCborMap>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>

namespace
{
constexpr int kMaxFiles = 5000;
constexpr qint64 kMaxBookBytes = qint64(512) << 20;
constexpr int kCoverW = 240, kCoverH = 360;

QString cacheDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/reader"); }
QString dataDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/reader"); }
QString documentsDir() { return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation); }

QString kindOf(const QString &path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    return s == QLatin1String("epub") ? QStringLiteral("epub") : s == QLatin1String("pdf") ? QStringLiteral("pdf") : QString();
}

QString keyOf(const QString &path, qint64 size, qint64 mtime)
{
    return QString::fromLatin1(QCryptographicHash::hash((path + u'|' + QString::number(size) + u'|' + QString::number(mtime)).toUtf8(),
                                                        QCryptographicHash::Sha1).toHex().left(24));
}

// A PDF's id for its marks file: its path (PDFs have no identifier of their own here)
QString pdfId(const QString &path)
{
    return QStringLiteral("pdf-") + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex().left(20));
}

QJsonObject readJson(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (16 << 20)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void writeJson(const QString &file, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
}

bool saveCover(const QImage &img, const QString &file)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QImageWriter w(file, "png");
    w.setQuality(50);   // zlib level 4: Qt 6.8 reads 0–10 here as raw
    return w.write(img);
}

// A colour for a book drawn without a cover picture: from its title, among
// the board's cover colours
QString hueOf(const QString &title)
{
    static const QStringList hues{QStringLiteral("#1E3A8A"), QStringLiteral("#9A3412"), QStringLiteral("#0F766E"), QStringLiteral("#0369A1"),
                                  QStringLiteral("#A16207"), QStringLiteral("#BE185D"), QStringLiteral("#7C2D12"), QStringLiteral("#312E81"),
                                  QStringLiteral("#6D28D9"), QStringLiteral("#155E75"), QStringLiteral("#4D7C0F"), QStringLiteral("#334155")};
    uint h = 0;
    for (const QChar c : title) h = h * 31 + c.unicode();
    return hues.at(int(h % uint(hues.size())));
}
}

BookLibrary::BookLibrary(QObject *parent)
    : QObject(parent), m_settings(settingsPath(), QSettings::IniFormat)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(1500);
    connect(&m_debounce, &QTimer::timeout, this, &BookLibrary::startScan);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    loadCache();
    rebuild();
    QTimer::singleShot(0, this, &BookLibrary::refresh);
}

BookLibrary *BookLibrary::instance()
{
    static BookLibrary *lib = new BookLibrary(qApp);
    return lib;
}

BookLibrary *BookLibrary::create(QQmlEngine *, QJSEngine *)
{
    BookLibrary *lib = instance();
    QJSEngine::setObjectOwnership(lib, QJSEngine::CppOwnership);
    return lib;
}

QString BookLibrary::settingsPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/reader.conf");
}

QString BookLibrary::booksFolder() const { return documentsDir() + QStringLiteral("/Books"); }

QStringList BookLibrary::folders() const { return m_settings.value(QStringLiteral("library/folders")).toStringList(); }

bool BookLibrary::isBookFile(const QString &path) const { return !kindOf(path).isEmpty(); }

// ---- scanning -------------------------------------------------------------------------------

QStringList BookLibrary::filesNow() const
{
    QStringList roots{booksFolder()};
    roots += folders();
    QStringList out;
    for (const QString &root : std::as_const(roots)) {
        if (!QFileInfo(root).isDir()) continue;
        // Three folders deep is plenty for a library; hidden folders are skipped
        QDirIterator it(root, {QStringLiteral("*.epub"), QStringLiteral("*.pdf"), QStringLiteral("*.EPUB"), QStringLiteral("*.PDF")},
                        QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (it.hasNext() && out.size() < kMaxFiles) {
            const QString p = it.next();
            const QString rel = p.mid(root.size());
            if (rel.count(u'/') > 3 || rel.contains(QLatin1String("/."))) continue;
            if (!out.contains(p)) out << p;
        }
    }
    return out;
}

void BookLibrary::refresh()
{
    // Watch the folders (and their folders, one level down)
    if (!m_watch.directories().isEmpty()) m_watch.removePaths(m_watch.directories());
    QStringList roots{booksFolder()};
    roots += folders();
    for (const QString &r : std::as_const(roots)) {
        if (!QFileInfo(r).isDir()) continue;
        m_watch.addPath(r);
        for (const QFileInfo &d : QDir(r).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) m_watch.addPath(d.absoluteFilePath());
    }
    startScan();
    scanDocuments();
    emit readingChanged();
}

void BookLibrary::startScan()
{
    if (m_scanning) {
        m_scanAgain = true;
        return;
    }
    const QStringList files = filesNow();
    // What's new or changed since it was last read
    QStringList todo;
    for (const QString &p : files) {
        const QFileInfo fi(p);
        const Entry e = m_cache.value(p);
        if (e.path.isEmpty() || e.size != fi.size() || e.mtime != fi.lastModified().toMSecsSinceEpoch()) todo << p;
    }
    // Gone ones leave the list (and their covers)
    bool changed = false;
    for (auto it = m_cache.begin(); it != m_cache.end();) {
        if (!files.contains(it.key())) {
            if (!it->cover.isEmpty()) QFile::remove(cacheDir() + QStringLiteral("/covers/") + it->cover);
            it = m_cache.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed) {
        saveCache();
        rebuild();
    }
    if (todo.isEmpty()) {
        rebuild();
        return;
    }
    m_scanning = true;
    emit scanningChanged();
    QPointer<BookLibrary> self(this);
    // One safe book reader and one safe PDF reader for the whole scan, one file at a time
    (void)QtConcurrent::run([self, todo] {
        QList<Entry> out;
        pdfrender::Client books, pdfs;
        books.setProgram(bookcores::program());
        for (const QString &path : todo) {
            const QFileInfo fi(path);
            Entry e;
            e.path = path;
            e.kind = kindOf(path);
            e.size = fi.size();
            e.mtime = fi.lastModified().toMSecsSinceEpoch();
            e.title = fi.completeBaseName();
            e.status = QStringLiteral("ok");
            QFile f(path);
            if (e.size <= 0 || e.size > kMaxBookBytes || !f.open(QIODevice::ReadOnly)) {
                e.status = QStringLiteral("unreadable");
                out << e;
                continue;
            }
            const QByteArray bytes = f.readAll();
            e.sha = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
            const QString coverName = keyOf(path, e.size, e.mtime) + QStringLiteral(".png");
            QImage cover;
            if (e.kind == QLatin1String("epub")) {
                if (!books.ensure(bytes.size())) { e.status = QStringLiteral("unreadable"); out << e; continue; }
                const pdfrender::Reply r = books.call(QStringLiteral("scan"), {{QLatin1String("epub"), bytes}, {QLatin1String("w"), kCoverW},
                                                                              {QLatin1String("h"), kCoverH}}, 30000, (qint64(kCoverW) * kCoverH * 4) + (1 << 20));
                pdfrender::Reader m(r.result);
                const QString status = m.text("status", 20);
                pdfrender::Reader meta(m.object("meta", true));
                const QString title = pdfrender::cleanText(meta.text("title", 4000, true), 300).simplified();
                if (!title.isEmpty()) e.title = title;
                for (const QCborValue &v : meta.array("authors", 20, true)) {
                    QString a;
                    if (pdfrender::Reader::textOf(v, 2000, &a)) e.authors << pdfrender::cleanText(a, 200).simplified();
                }
                e.identifier = meta.text("identifier", 4000, true).left(500);
                e.lockedBy = pdfrender::cleanText(meta.text("lockedBy", 100, true), 40);
                e.chapters = int(m.array("chapters", 5000, true).size());
                if (m.has("image")) cover = pdfrender::imageFrom(m.map().value(QLatin1String("image")), kCoverW, kCoverH, false);
                if (!r.ok || !m.ok() || !meta.ok()) {
                    if (r.ok) books.kill(QStringLiteral("library: a bad answer"));
                    e.status = QStringLiteral("unreadable");
                } else if (status == QLatin1String("drm")) {
                    e.locked = true;
                } else if (status != QLatin1String("ok")) {
                    e.status = status;
                }
            } else {
                if (!pdfs.ensure(bytes.size())) { e.status = QStringLiteral("unreadable"); out << e; continue; }
                const pdfrender::Reply r = pdfs.call(QStringLiteral("preview"), {{QLatin1String("key"), coverName}, {QLatin1String("pdf"), bytes},
                                                                                {QLatin1String("page"), 0}, {QLatin1String("size"), kCoverH},
                                                                                {QLatin1String("fit"), QLatin1String("box")}},
                                                     30000, qint64(kCoverH) * kCoverH * 4 + 65536);
                pdfrender::Reader m(r.result);
                const QString status = m.text("status", 16);
                e.pages = int(m.integer("pages", 0, 10'000'000));
                if (m.has("image")) cover = pdfrender::imageFrom(m.map().value(QLatin1String("image")), kCoverH, kCoverH, false);
                if (!r.ok || !m.ok()) {
                    if (r.ok) pdfs.kill(QStringLiteral("library: a bad answer"));
                    e.status = QStringLiteral("unreadable");
                } else if (status == QLatin1String("password")) {
                    e.locked = true;
                    e.lockedBy = QStringLiteral("password");
                } else if (status != QLatin1String("ok")) {
                    e.status = QStringLiteral("damaged");
                }
            }
            if (!cover.isNull() && saveCover(cover, cacheDir() + QStringLiteral("/covers/") + coverName)) e.cover = coverName;
            out << e;
        }
        books.stop();
        pdfs.stop();
        QMetaObject::invokeMethod(qApp, [self, out] {
            if (self) self->scanned(out);
        }, Qt::QueuedConnection);
    });
}

void BookLibrary::scanned(const QList<Entry> &entries)
{
    QVariantList report;
    for (const Entry &e : entries) {
        const Entry old = m_cache.value(e.path);
        if (!old.cover.isEmpty() && old.cover != e.cover) QFile::remove(cacheDir() + QStringLiteral("/covers/") + old.cover);
        m_cache.insert(e.path, e);
        // Books being added: say how each went
        for (int i = 0; i < m_addingItems.size(); ++i) {
            QVariantMap it = m_addingItems[i].toMap();
            if (it.value(QStringLiteral("path")).toString() != e.path) continue;
            it.insert(QStringLiteral("status"), e.locked ? QStringLiteral("locked") : e.status == QLatin1String("ok") ? QStringLiteral("added") : QStringLiteral("failed"));
            it.insert(QStringLiteral("title"), e.title);
            it.insert(QStringLiteral("chapters"), e.chapters);
            it.insert(QStringLiteral("pages"), e.pages);
            it.insert(QStringLiteral("kind"), e.kind);
            m_addingItems[i] = it;
        }
    }
    saveCache();
    m_scanning = false;
    emit scanningChanged();
    rebuild();
    if (!m_addingItems.isEmpty()) emit adding(m_addingItems);
    if (m_scanAgain) {
        m_scanAgain = false;
        startScan();
    }
}

// The list QML shows: the cache, with each book's place from its marks file
void BookLibrary::rebuild()
{
    QVariantList list;
    QVariantList marks;
    const QDateTime nowTime = QDateTime::currentDateTime();
    for (const Entry &e : std::as_const(m_cache)) {
        if (e.status != QLatin1String("ok") && !e.locked) continue;   // not a book after all
        // The same id the book's marks file is under (bookdocument.cpp)
        const QString id = e.kind == QLatin1String("pdf") ? pdfId(e.path)
            : QString::fromLatin1(QCryptographicHash::hash(e.identifier.trimmed().isEmpty() ? e.sha.toLatin1() : e.identifier.trimmed().toUtf8(),
                                                           QCryptographicHash::Sha256).toHex().left(20));
        const QJsonObject m = readJson(bookcores::marksPath(id));
        const QJsonObject where = m.value(QLatin1String("where")).toObject();
        double progress = where.value(QLatin1String("progress")).toDouble();
        if (e.kind == QLatin1String("pdf") && e.pages > 0 && m.contains(QLatin1String("page")))
            progress = (m.value(QLatin1String("page")).toInt() + 1) / double(qMax(1, m.value(QLatin1String("pages")).toInt(e.pages)));
        const bool finished = m.value(QLatin1String("finished")).toBool() || progress >= 0.999;
        const QDateTime last = QDateTime::fromString(m.value(QLatin1String("lastRead")).toString(), Qt::ISODate);
        const double paceS = m.value(QLatin1String("paceSeconds")).toDouble(), paceP = m.value(QLatin1String("pacePages")).toDouble();
        // Time left: from this person's pace in this book once there's enough of it
        qint64 left = -1;
        if (progress > 0.02 && m.value(QLatin1String("seconds")).toInt() > 120)
            left = qint64(m.value(QLatin1String("seconds")).toInt() / progress * (1.0 - progress));
        int highlights = 0, notes = 0;
        for (const QJsonValue &v : m.value(QLatin1String("marks")).toArray()) {
            const QJsonObject h = v.toObject();
            ++highlights;
            if (!h.value(QLatin1String("note")).toString().trimmed().isEmpty()) ++notes;
            marks << QVariantMap{{QStringLiteral("path"), e.path}, {QStringLiteral("title"), e.title}, {QStringLiteral("quote"), h.value(QLatin1String("quote")).toString()},
                                 {QStringLiteral("note"), h.value(QLatin1String("note")).toString()}, {QStringLiteral("colour"), h.value(QLatin1String("colour")).toString()},
                                 {QStringLiteral("chapter"), h.value(QLatin1String("chapter")).toInt()}, {QStringLiteral("char"), h.value(QLatin1String("char")).toVariant()},
                                 {QStringLiteral("created"), h.value(QLatin1String("created")).toString()}};
        }
        Q_UNUSED(paceS)
        Q_UNUSED(paceP)
        list << QVariantMap{{QStringLiteral("path"), e.path}, {QStringLiteral("kind"), e.kind}, {QStringLiteral("title"), e.title},
                            {QStringLiteral("author"), e.authors.join(QStringLiteral(", "))}, {QStringLiteral("authors"), e.authors},
                            {QStringLiteral("cover"), e.cover.isEmpty() ? QString() : QUrl::fromLocalFile(cacheDir() + QStringLiteral("/covers/") + e.cover).toString()},
                            {QStringLiteral("hue"), hueOf(e.title)}, {QStringLiteral("locked"), e.locked}, {QStringLiteral("lockedBy"), e.lockedBy},
                            {QStringLiteral("progress"), progress}, {QStringLiteral("finished"), finished}, {QStringLiteral("started"), progress > 0 || last.isValid()},
                            {QStringLiteral("lastRead"), last.isValid() ? last.toMSecsSinceEpoch() : 0}, {QStringLiteral("added"), e.mtime},
                            {QStringLiteral("left"), left}, {QStringLiteral("chapters"), e.chapters}, {QStringLiteral("pages"), e.pages},
                            {QStringLiteral("size"), e.size}, {QStringLiteral("highlights"), highlights}, {QStringLiteral("notes"), notes},
                            {QStringLiteral("id"), id}, {QStringLiteral("folder"), QFileInfo(e.path).absolutePath()},
                            {QStringLiteral("inBooks"), e.path.startsWith(booksFolder() + u'/')},
                            {QStringLiteral("where"), where.toVariantMap()}};
    }
    // Most recently read first, then newest
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const qint64 lx = x.value(QStringLiteral("lastRead")).toLongLong(), ly = y.value(QStringLiteral("lastRead")).toLongLong();
        if (lx != ly) return lx > ly;
        return x.value(QStringLiteral("title")).toString().localeAwareCompare(y.value(QStringLiteral("title")).toString()) < 0;
    });
    std::sort(marks.begin(), marks.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("created")).toString() > b.toMap().value(QStringLiteral("created")).toString();
    });
    Q_UNUSED(nowTime)
    m_books = list;
    m_marks = marks;
    emit booksChanged();
}

void BookLibrary::loadCache()
{
    const QJsonObject o = readJson(cacheDir() + QStringLiteral("/library.json"));
    for (const QJsonValue &v : o.value(QLatin1String("books")).toArray()) {
        const QJsonObject b = v.toObject();
        Entry e;
        e.path = b.value(QLatin1String("path")).toString();
        e.kind = b.value(QLatin1String("kind")).toString();
        e.title = b.value(QLatin1String("title")).toString();
        e.identifier = b.value(QLatin1String("identifier")).toString();
        e.cover = b.value(QLatin1String("cover")).toString();
        e.sha = b.value(QLatin1String("sha256")).toString();
        e.lockedBy = b.value(QLatin1String("lockedBy")).toString();
        e.status = b.value(QLatin1String("status")).toString();
        for (const QJsonValue &a : b.value(QLatin1String("authors")).toArray()) e.authors << a.toString();
        e.size = b.value(QLatin1String("size")).toInteger();
        e.mtime = b.value(QLatin1String("mtime")).toInteger();
        e.chapters = b.value(QLatin1String("chapters")).toInt();
        e.pages = b.value(QLatin1String("pages")).toInt();
        e.locked = b.value(QLatin1String("locked")).toBool();
        if (!e.path.isEmpty()) m_cache.insert(e.path, e);
    }
}

void BookLibrary::saveCache() const
{
    QJsonArray all;
    for (const Entry &e : m_cache)
        all.append(QJsonObject{{QLatin1String("path"), e.path}, {QLatin1String("kind"), e.kind}, {QLatin1String("title"), e.title},
                               {QLatin1String("identifier"), e.identifier}, {QLatin1String("cover"), e.cover}, {QLatin1String("sha256"), e.sha}, {QLatin1String("lockedBy"), e.lockedBy},
                               {QLatin1String("status"), e.status}, {QLatin1String("authors"), QJsonArray::fromStringList(e.authors)},
                               {QLatin1String("size"), e.size}, {QLatin1String("mtime"), e.mtime}, {QLatin1String("chapters"), e.chapters},
                               {QLatin1String("pages"), e.pages}, {QLatin1String("locked"), e.locked}});
    writeJson(cacheDir() + QStringLiteral("/library.json"), QJsonObject{{QLatin1String("version"), 1}, {QLatin1String("books"), all}});
}

// ---- adding and removing ---------------------------------------------------------------------

void BookLibrary::addBooks(const QStringList &paths)
{
    const QString dest = booksFolder();
    QDir().mkpath(dest);
    m_addingItems.clear();
    for (const QString &p0 : paths) {
        const QString p = p0.startsWith(QLatin1String("file:")) ? QUrl(p0).toLocalFile() : p0;
        const QFileInfo fi(p);
        if (!fi.isFile() || kindOf(p).isEmpty()) continue;
        QString target = dest + u'/' + fi.fileName();
        // Already here (dropped from Documents › Books itself): nothing to copy
        if (fi.absoluteFilePath() != QFileInfo(target).absoluteFilePath()) {
            for (int n = 2; QFileInfo::exists(target); ++n)
                target = dest + u'/' + fi.completeBaseName() + QStringLiteral(" (%1).").arg(n) + fi.suffix();
            if (!QFile::copy(p, target)) {
                m_addingItems << QVariantMap{{QStringLiteral("name"), fi.fileName()}, {QStringLiteral("path"), target}, {QStringLiteral("status"), QStringLiteral("failed")},
                                             {QStringLiteral("detail"), tr("It couldn’t be copied into Books.")}};
                continue;
            }
        }
        m_addingItems << QVariantMap{{QStringLiteral("name"), fi.fileName()}, {QStringLiteral("path"), target}, {QStringLiteral("status"), QStringLiteral("reading")},
                                     {QStringLiteral("kind"), kindOf(p)}};
    }
    emit adding(m_addingItems);
    startScan();
}

QString BookLibrary::removeBook(const QString &path)
{
    if (!m_cache.contains(path)) return tr("That book isn’t in the library.");
    if (!QFile::moveToTrash(path)) return tr("“%1” couldn’t be moved to the Trash.").arg(QFileInfo(path).fileName());
    startScan();
    return {};
}

void BookLibrary::addFolder(const QString &path)
{
    QStringList f = folders();
    const QString p = QFileInfo(path).absoluteFilePath();
    if (p.isEmpty() || f.contains(p) || p == booksFolder()) return;
    f << p;
    m_settings.setValue(QStringLiteral("library/folders"), f);
    emit foldersChanged();
    refresh();
}

void BookLibrary::removeFolder(const QString &path)
{
    QStringList f = folders();
    f.removeAll(path);
    m_settings.setValue(QStringLiteral("library/folders"), f);
    emit foldersChanged();
    refresh();
}

QVariantMap BookLibrary::details(const QString &path) const
{
    QVariantMap out;
    for (const QVariant &v : m_books) {
        const QVariantMap b = v.toMap();
        if (b.value(QStringLiteral("path")).toString() != path) continue;
        out = b;
        const QJsonObject m = readJson(bookcores::marksPath(b.value(QStringLiteral("id")).toString()));
        // Reading sessions by day, the last 14 days that had any
        const QJsonObject days = m.value(QLatin1String("days")).toObject();
        QStringList keys = days.keys();
        std::sort(keys.begin(), keys.end());
        QVariantList sessions;
        for (const QString &k : keys.mid(qMax(0, int(keys.size()) - 14)))
            sessions << QVariantMap{{QStringLiteral("day"), k}, {QStringLiteral("minutes"), days.value(k).toInt() / 60.0}};
        out.insert(QStringLiteral("sessions"), sessions);
        out.insert(QStringLiteral("seconds"), m.value(QLatin1String("seconds")).toInt());
        out.insert(QStringLiteral("language"), QString());
        break;
    }
    return out;
}

// ---- reading time ------------------------------------------------------------------------------

QVariantList BookLibrary::week() const
{
    const QJsonObject days = readJson(dataDir() + QStringLiteral("/reading.json")).value(QLatin1String("days")).toObject();
    const QDate today = QDate::currentDate();
    const QDate monday = today.addDays(1 - today.dayOfWeek());
    QVariantList out;
    for (int i = 0; i < 7; ++i) {
        const QDate d = monday.addDays(i);
        // The day's first letter (the narrow names are numbers in some locales)
        out << QVariantMap{{QStringLiteral("day"), QLocale().dayName(d.dayOfWeek(), QLocale::ShortFormat).left(1).toUpper()},
                           {QStringLiteral("minutes"), days.value(d.toString(Qt::ISODate)).toInt() / 60.0}, {QStringLiteral("today"), d == today},
                           {QStringLiteral("future"), d > today}};
    }
    return out;
}

int BookLibrary::weekMinutes() const
{
    double total = 0;
    for (const QVariant &v : week()) total += v.toMap().value(QStringLiteral("minutes")).toDouble();
    return int(total + 0.5);
}

// ---- documents: Recent, PDFs and Markdown in Documents ------------------------------------------

void BookLibrary::noteOpened(const QString &path)
{
    QStringList r = m_settings.value(QStringLiteral("library/recent")).toStringList();
    r.removeAll(path);
    r.prepend(path);
    m_settings.setValue(QStringLiteral("library/recent"), r.mid(0, 40));
    emit recentChanged();
}

QVariantList BookLibrary::recent() const
{
    QVariantList out;
    for (const QString &p : m_settings.value(QStringLiteral("library/recent")).toStringList()) {
        const QFileInfo fi(p);
        if (!fi.exists()) continue;
        const QString s = fi.suffix().toLower();
        out << QVariantMap{{QStringLiteral("path"), p}, {QStringLiteral("name"), fi.fileName()}, {QStringLiteral("folder"), fi.absolutePath()},
                           {QStringLiteral("kind"), s == QLatin1String("md") || s == QLatin1String("markdown") ? QStringLiteral("markdown") : fi.isDir() ? QStringLiteral("folder") : s},
                           {QStringLiteral("modified"), fi.lastModified().toMSecsSinceEpoch()}};
    }
    return out;
}

void BookLibrary::scanDocuments()
{
    QPointer<BookLibrary> self(this);
    const QString root = documentsDir();
    (void)QtConcurrent::run([self, root] {
        QVariantList out;
        QDirIterator it(root, {QStringLiteral("*.pdf"), QStringLiteral("*.md"), QStringLiteral("*.markdown"), QStringLiteral("*.PDF")},
                        QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (it.hasNext() && out.size() < 2000) {
            const QString p = it.next();
            const QString rel = p.mid(root.size());
            if (rel.count(u'/') > 4 || rel.contains(QLatin1String("/."))) continue;
            const QFileInfo fi(p);
            out << QVariantMap{{QStringLiteral("path"), p}, {QStringLiteral("name"), fi.fileName()}, {QStringLiteral("folder"), fi.absolutePath()},
                               {QStringLiteral("kind"), fi.suffix().toLower() == QLatin1String("pdf") ? QStringLiteral("pdf") : QStringLiteral("markdown")},
                               {QStringLiteral("modified"), fi.lastModified().toMSecsSinceEpoch()}, {QStringLiteral("size"), fi.size()}};
        }
        std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value(QStringLiteral("modified")).toLongLong() > b.toMap().value(QStringLiteral("modified")).toLongLong();
        });
        QMetaObject::invokeMethod(qApp, [self, out] {
            if (!self) return;
            self->m_documents = out;
            emit self->documentsChanged();
        }, Qt::QueuedConnection);
    });
}

void BookLibrary::notePdfPage(const QString &path, int page, int pages)
{
    const QString file = bookcores::marksPath(pdfId(path));
    QJsonObject m = readJson(file);
    if (m.value(QLatin1String("page")).toInt(-1) == page && m.value(QLatin1String("pages")).toInt() == pages) return;
    m.insert(QLatin1String("kind"), QStringLiteral("pdf"));
    m.insert(QLatin1String("path"), path);
    m.insert(QLatin1String("page"), page);
    m.insert(QLatin1String("pages"), pages);
    m.insert(QLatin1String("lastRead"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    QJsonObject where{{QLatin1String("progress"), pages > 0 ? (page + 1) / double(pages) : 0.0}};
    m.insert(QLatin1String("where"), where);
    writeJson(file, m);
    // Only a library PDF changes what the library shows
    if (m_cache.contains(path)) QTimer::singleShot(0, this, &BookLibrary::rebuild);
}

int BookLibrary::pdfPage(const QString &path) const
{
    return readJson(bookcores::marksPath(pdfId(path))).value(QLatin1String("page")).toInt(0);
}

// ---- Look -------------------------------------------------------------------------------------

QVariantMap BookLibrary::look() const
{
    // The design's defaults: paper, Zirah's serif, 18 px, comfortable lines and margins
    static const QVariantMap defaults{{QStringLiteral("paper"), QStringLiteral("paper")}, {QStringLiteral("font"), QStringLiteral("P052")},
                                      {QStringLiteral("size"), 18}, {QStringLiteral("lines"), 1.5}, {QStringLiteral("margins"), QStringLiteral("medium")},
                                      {QStringLiteral("layout"), QStringLiteral("auto")}, {QStringLiteral("justify"), true},
                                      {QStringLiteral("bookFonts"), false}, {QStringLiteral("pdfNight"), false}};
    QVariantMap out;
    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it)
        out.insert(it.key(), m_settings.value(QStringLiteral("look/") + it.key(), it.value()));
    return out;
}

void BookLibrary::setLook(const QString &key, const QVariant &value)
{
    if (key.isEmpty() || key.contains(u'/')) return;
    m_settings.setValue(QStringLiteral("look/") + key, value);
    emit lookChanged();
}

// ---- the welcome card after the rename -----------------------------------------------------------

bool BookLibrary::welcomePending() const { return m_settings.value(QStringLiteral("welcome/pending")).toBool(); }

QVariantMap BookLibrary::welcome() const
{
    return QVariantMap{{QStringLiteral("settings"), m_settings.value(QStringLiteral("welcome/settings")).toBool()},
                       {QStringLiteral("signatures"), m_settings.value(QStringLiteral("welcome/signatures")).toInt()},
                       {QStringLiteral("openWith"), m_settings.value(QStringLiteral("welcome/openWith")).toInt()},
                       {QStringLiteral("dock"), m_settings.value(QStringLiteral("welcome/dock")).toBool()}};
}

void BookLibrary::dismissWelcome()
{
    m_settings.setValue(QStringLiteral("welcome/pending"), false);
    emit welcomeChanged();
}
