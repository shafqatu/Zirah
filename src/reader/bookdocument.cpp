#include "bookdocument.h"

#include <QCache>
#include <QCborArray>
#include <QCborMap>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QRunnable>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>
#include <atomic>

namespace
{
constexpr qint64 kMaxBookBytes = qint64(512) << 20;   // the biggest EPUB opened
constexpr int kMaxChapters = 5000;

QMutex s_coresLock;
QHash<int, std::shared_ptr<BookCore>> s_cores;
std::atomic<int> s_nextId{1};

// Rendered pages, by id; cost in kilobytes (about 120 MB)
QMutex s_cacheLock;
QCache<QString, QImage> s_cache(120 * 1024);

QString paperHex(const QString &paper)
{
    QString hex = paper;
    if (hex.startsWith(u'#')) hex.remove(0, 1);
    bool ok = false;
    hex.toUInt(&ok, 16);
    return ok && hex.size() == 6 ? hex.toLower() : QStringLiteral("ffffff");
}

QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate); }

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces).left(13); }

const QStringList kColours{QStringLiteral("yellow"), QStringLiteral("green"), QStringLiteral("blue"), QStringLiteral("pink"), QStringLiteral("purple")};
}

// ---- the registry the page provider reads -----------------------------------------------

namespace bookcores
{
int add(const std::shared_ptr<BookCore> &core)
{
    const int id = s_nextId++;
    QMutexLocker l(&s_coresLock);
    s_cores.insert(id, core);
    return id;
}

std::shared_ptr<BookCore> get(int id)
{
    QMutexLocker l(&s_coresLock);
    return s_cores.value(id);
}

void remove(int id)
{
    QMutexLocker l(&s_coresLock);
    s_cores.remove(id);
}

QString program()
{
    const QString env = qEnvironmentVariable("ZIRAH_READER_BOOK");
    if (!env.isEmpty()) return env;
    const QString installed = QStringLiteral("/usr/libexec/zirah-reader-book");
    if (QFileInfo(installed).isExecutable()) return installed;
#if defined(ZIRAH_READER_BOOK_DEV) && defined(ZIRAH_BUILD_DIR)
    // Only a program running from a build tree uses that tree's reader
    const QString self = QCoreApplication::applicationFilePath();
    if (!self.isEmpty() && self.startsWith(QStringLiteral(ZIRAH_BUILD_DIR) + u'/')) return QStringLiteral(ZIRAH_READER_BOOK_DEV);
#endif
    return installed;
}

QString marksDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/reader/books");
}

QString marksPath(const QString &bookId)
{
    // Ids are ours (hex), never a book's words
    QString safe;
    for (const QChar c : bookId)
        if (c.isLetterOrNumber() || c == u'-') safe += c;
    return marksDir() + u'/' + safe.left(64) + QStringLiteral(".json");
}

void addReading(const QString &bookId, int seconds)
{
    if (seconds <= 0) return;
    const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/reader/reading.json");
    QFile f(file);
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    QJsonObject days = o.value(QLatin1String("days")).toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    days.insert(today, days.value(today).toInt() + seconds);
    // A year of days at most
    const QString oldest = QDate::currentDate().addDays(-370).toString(Qt::ISODate);
    for (const QString &k : days.keys())
        if (k < oldest) days.remove(k);
    o.insert(QLatin1String("days"), days);
    o.insert(QLatin1String("last"), bookId);
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile out(file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        out.commit();
    }
}
}

// ---- the document -------------------------------------------------------------------------

BookDocument::BookDocument(QObject *parent) : QObject(parent), m_core(std::make_shared<BookCore>())
{
    m_core->reader.setProgram(bookcores::program());
    m_id = bookcores::add(m_core);
}

BookDocument::~BookDocument()
{
    bookcores::remove(m_id);
    BookPageProvider::forget(m_id);
    m_core->reader.stop();
}

QString BookDocument::title() const
{
    const QString t = m_meta.value(QStringLiteral("title")).toString();
    return t.isEmpty() ? QFileInfo(m_path).completeBaseName() : t;
}

QString BookDocument::author() const
{
    const QStringList a = m_meta.value(QStringLiteral("authors")).toStringList();
    if (a.size() <= 2) return a.join(QStringLiteral(" and "));
    return a.mid(0, a.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + a.last();
}

QVariantList BookDocument::pageCounts() const
{
    QVariantList out;
    for (int n : m_pages) out << n;
    return out;
}

QVariantList BookDocument::chapterTitles() const
{
    QVariantList out;
    for (int i = 0; i < m_chapterNames.size(); ++i) out << chapterTitle(i);
    return out;
}

QString BookDocument::chapterTitle(int chapter) const
{
    // The first contents entry in that chapter, else the one before it
    QString best;
    for (const QVariant &v : m_toc) {
        const QVariantMap e = v.toMap();
        const int c = e.value(QStringLiteral("chapter")).toInt();
        if (c == chapter) return e.value(QStringLiteral("title")).toString();
        if (c < chapter) best = e.value(QStringLiteral("title")).toString();
    }
    return best.isEmpty() ? tr("Chapter %1").arg(chapter + 1) : best;
}

void BookDocument::open(const QString &path)
{
    m_path = QFileInfo(path).absoluteFilePath();
    m_status = QStringLiteral("opening");
    emit openedChanged();
    QPointer<BookDocument> self(this);
    std::shared_ptr<BookCore> core = m_core;
    const QString file = m_path;
    (void)QtConcurrent::run([self, core, file] {
        QString status, error;
        QVariantMap meta;
        QStringList chapters;
        QByteArray sha;
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) {
            status = QStringLiteral("error");
            error = QCoreApplication::translate("BookDocument", "“%1” couldn’t be read.").arg(QFileInfo(file).fileName());
        } else if (f.size() > kMaxBookBytes) {
            status = QStringLiteral("too-big");
        } else {
            const QByteArray bytes = f.readAll();
            sha = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
            if (!core->reader.ensure(bytes.size())) {
                status = QStringLiteral("error");
                error = QCoreApplication::translate("BookDocument", "Zirah Reader’s safe book reader couldn’t start, so the book wasn’t opened.");
            } else {
                QMutexLocker l(&core->lock);
                const pdfrender::Reply r = core->reader.call(QStringLiteral("open"), {{QLatin1String("epub"), bytes}}, 30000);
                pdfrender::Reader m(r.result);
                status = r.ok ? m.text("status", 20) : QStringLiteral("error");
                pdfrender::Reader mm(m.object("meta", true));
                for (const char *k : {"title", "language", "publisher", "date", "description", "identifier", "lockedBy", "version"})
                    meta.insert(QString::fromLatin1(k), pdfrender::cleanText(mm.text(k, 4000, true), 2000));
                QStringList authors;
                for (const QCborValue &v : mm.array("authors", 20, true)) {
                    QString a;
                    if (pdfrender::Reader::textOf(v, 2000, &a)) authors << pdfrender::cleanText(a, 300);
                }
                meta.insert(QStringLiteral("authors"), authors);
                meta.insert(QStringLiteral("cover"), mm.boolean("cover", false, true));
                for (const QCborValue &v : m.array("chapters", kMaxChapters, true)) {
                    QString c;
                    pdfrender::Reader::textOf(v, 2000, &c);
                    chapters << c;
                }
                if (r.ok && (!m.ok() || !mm.ok())) {
                    core->reader.kill(QStringLiteral("a bad answer to open"));
                    status = QStringLiteral("error");
                }
                if (r.died) {
                    status = QStringLiteral("error");
                    error = QCoreApplication::translate("BookDocument", "This book stopped Zirah’s safe book reader. It may be damaged, or made to attack e-book readers.");
                }
                static const QStringList known{QStringLiteral("ok"), QStringLiteral("drm"), QStringLiteral("not-epub"), QStringLiteral("damaged"), QStringLiteral("error")};
                if (!known.contains(status)) status = QStringLiteral("error");
                if (status == QLatin1String("ok") && chapters.isEmpty()) status = QStringLiteral("damaged");
            }
        }
        QMetaObject::invokeMethod(qApp, [self, status, error, meta, chapters, sha] {
            if (self) self->finishOpen(status, error, meta, chapters, sha);
        }, Qt::QueuedConnection);
    });
}

void BookDocument::finishOpen(const QString &status, const QString &error, const QVariantMap &meta, const QStringList &chapters, const QByteArray &sha)
{
    m_status = status;
    m_error = error;
    m_meta = meta;
    m_chapterNames = chapters;
    m_sha = sha;
    const QString ident = meta.value(QStringLiteral("identifier")).toString().trimmed();
    m_bookId = QString::fromLatin1(QCryptographicHash::hash(ident.isEmpty() ? sha : ident.toUtf8(), QCryptographicHash::Sha256).toHex().left(20));
    if (status != QLatin1String("ok")) m_core->reader.stop();
    if (m_error.isEmpty()) {
        if (status == QLatin1String("not-epub")) m_error = tr("“%1” isn’t an EPUB book.").arg(QFileInfo(m_path).fileName());
        else if (status == QLatin1String("damaged")) m_error = tr("“%1” is damaged: its chapters couldn’t be read.").arg(QFileInfo(m_path).fileName());
        else if (status == QLatin1String("too-big")) m_error = tr("“%1” is too big for Zirah Reader.").arg(QFileInfo(m_path).fileName());
    }
    if (status == QLatin1String("ok")) loadMarks();
    emit openedChanged();
    emit marksChanged();
}

// ---- layout --------------------------------------------------------------------------------

void BookDocument::layout(qreal w, qreal h, qreal em, const QString &css, bool bookCss, bool scroll)
{
    m_layoutWanted = QVariantMap{{QStringLiteral("w"), qBound(80.0, double(w), 4000.0)}, {QStringLiteral("h"), qBound(80.0, double(h), 6000.0)},
                                 {QStringLiteral("em"), qBound(6.0, double(em), 96.0)}, {QStringLiteral("css"), css.left(20000)},
                                 {QStringLiteral("bookCss"), bookCss}, {QStringLiteral("scroll"), scroll}};
    if (m_status != QLatin1String("ok")) return;
    if (m_laying) {
        m_layoutQueued = true;
        return;
    }
    runLayout();
}

void BookDocument::runLayout()
{
    m_laying = true;
    m_layoutQueued = false;
    emit layingChanged();
    QPointer<BookDocument> self(this);
    std::shared_ptr<BookCore> core = m_core;
    const QVariantMap want = m_layoutWanted;
    const int chapters = int(m_chapterNames.size());
    (void)QtConcurrent::run([self, core, want, chapters] {
        QList<int> pages;
        QVariantList toc, heights;
        QVariantMap missing;
        int total = 0;
        bool ok = false;
        {
            QMutexLocker l(&core->lock);
            QCborMap args;
            for (auto it = want.cbegin(); it != want.cend(); ++it) args.insert(it.key(), QCborValue::fromVariant(it.value()));
            const pdfrender::Reply r = core->reader.call(QStringLiteral("layout"), args, 120000);
            pdfrender::Reader m(r.result);
            const QCborArray counts = m.array("chapters", kMaxChapters);
            for (const QCborValue &v : counts) {
                qint64 n = 0;
                if (!pdfrender::Reader::integerOf(v, 0, 20000, &n)) m.fail();
                pages << int(n);
                total += int(n);
            }
            for (const QCborValue &v : m.array("toc", 4000, true)) {
                pdfrender::Reader e(v);
                const QString t = pdfrender::cleanText(e.text("title", 2000), 300);
                const int c = int(e.integer("chapter", -1, kMaxChapters));
                const int p = int(e.integer("page", -1, 20000));
                const int lv = int(e.integer("level", 0, 10));
                if (!e.ok()) { m.fail(); break; }
                if (c >= 0 && c < chapters) toc << QVariantMap{{QStringLiteral("title"), t}, {QStringLiteral("chapter"), c}, {QStringLiteral("page"), qMax(0, p)}, {QStringLiteral("level"), lv}};
            }
            if (want.value(QStringLiteral("scroll")).toBool()) {
                for (const QCborValue &v : m.array("heights", kMaxChapters)) {
                    double hh = 0;
                    if (!pdfrender::Reader::realOf(v, 0, 1e7, &hh)) m.fail();
                    heights << hh;
                }
            }
            // Letters drawn as boxes (no font for them here)
            if (m.has("missing")) {
                pdfrender::Reader x(m.map().value(QLatin1String("missing")));
                QVariantList shares;
                for (const QCborValue &v : x.array("chapters", kMaxChapters)) {
                    double sh = 0;
                    if (!pdfrender::Reader::realOf(v, 0, 1, &sh)) x.fail();
                    shares << sh;
                }
                missing = {{QStringLiteral("share"), x.real("share", 0, 1)}, {QStringLiteral("chapters"), shares},
                           {QStringLiteral("cjk"), x.boolean("cjk")}, {QStringLiteral("other"), x.boolean("other")}};
                if (!x.ok() || shares.size() != chapters) m.fail();
            }
            ok = r.ok && m.ok() && pages.size() == chapters;
            if (r.ok && !ok) core->reader.kill(QStringLiteral("a bad answer to layout"));
            if (ok) {
                // The pages drawn from now on are this layout's
                ++core->revision;
                core->pageW = want.value(QStringLiteral("w")).toDouble();
                core->pageH = want.value(QStringLiteral("scroll")).toBool() ? 200000.0 : want.value(QStringLiteral("h")).toDouble();
                core->scroll = want.value(QStringLiteral("scroll")).toBool();
                core->pages = pages;
            }
        }
        const int revision = core->revision;
        QMetaObject::invokeMethod(qApp, [self, ok, pages, total, toc, heights, missing, want, revision] {
            if (!self) return;
            self->m_laying = false;
            if (ok) {
                self->m_pages = pages;
                self->m_total = total;
                self->m_toc = toc;
                self->m_heights = heights;
                self->m_missing = missing;
                self->m_pageW = want.value(QStringLiteral("w")).toDouble();
                self->m_pageH = want.value(QStringLiteral("h")).toDouble();
                self->m_scroll = want.value(QStringLiteral("scroll")).toBool();
                self->m_revision = revision;
                self->m_wordCache.clear();
                self->m_linkCache.clear();
                emit self->layoutChanged();
            } else if (self->m_status == QLatin1String("ok")) {
                self->m_status = QStringLiteral("error");
                self->m_error = BookDocument::tr("The book couldn’t be laid out. It may be damaged, or made to attack e-book readers.");
                emit self->openedChanged();
            }
            emit self->layingChanged();
            if (self->m_layoutQueued) self->runLayout();
        }, Qt::QueuedConnection);
    });
}

QVariantList BookDocument::words(int chapter, int page)
{
    if (chapter < 0 || chapter >= m_pages.size() || page < 0 || page >= m_pages[chapter]) return {};
    const quint64 key = (quint64(chapter) << 32) | quint64(page);
    if (m_wordCache.contains(key)) return m_wordCache.value(key);
    QVariantList out;
    {
        QMutexLocker l(&m_core->lock);
        const pdfrender::Reply r = m_core->reader.call(QStringLiteral("words"), {{QLatin1String("chapter"), chapter}, {QLatin1String("page"), page}});
        if (!r.ok) return {};
        pdfrender::Reader m(r.result);
        for (const QCborValue &v : m.array("words", 20000)) {
            const QCborArray a = v.toArray();
            double x = 0, y = 0, w = 0, h = 0;
            qint64 c = 0, n = 0, line = 0;
            QString t;
            if (a.size() != 8 || !pdfrender::Reader::realOf(a.at(0), -1e6, 1e6, &x) || !pdfrender::Reader::realOf(a.at(1), -1e6, 1e7, &y)
                || !pdfrender::Reader::realOf(a.at(2), 0, 1e6, &w) || !pdfrender::Reader::realOf(a.at(3), 0, 1e6, &h)
                || !pdfrender::Reader::integerOf(a.at(4), 0, qint64(1) << 40, &c) || !pdfrender::Reader::integerOf(a.at(5), 0, 100000, &n)
                || !pdfrender::Reader::textOf(a.at(6), 2000, &t) || !pdfrender::Reader::integerOf(a.at(7), 0, 1000000, &line)) {
                m.fail();
                break;
            }
            out << QVariantMap{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("w"), w}, {QStringLiteral("h"), h},
                               {QStringLiteral("c"), c}, {QStringLiteral("n"), n}, {QStringLiteral("t"), t}, {QStringLiteral("l"), line}};
        }
        if (!m.ok()) {
            m_core->reader.kill(QStringLiteral("a bad answer to words"));
            return {};
        }
    }
    m_wordCache.insert(key, out);
    return out;
}

int BookDocument::locate(int chapter, qint64 character)
{
    if (chapter < 0 || chapter >= m_pages.size()) return 0;
    QMutexLocker l(&m_core->lock);
    const pdfrender::Reply r = m_core->reader.call(QStringLiteral("locate"), {{QLatin1String("chapter"), chapter}, {QLatin1String("char"), character}});
    pdfrender::Reader m(r.result);
    const int page = int(m.integer("page", 0, qMax(0, m_pages[chapter] - 1)));
    return r.ok && m.ok() ? page : 0;
}

QVariantList BookDocument::links(int chapter, int page)
{
    if (chapter < 0 || chapter >= m_pages.size() || page < 0 || page >= m_pages[chapter]) return {};
    const quint64 key = (quint64(chapter) << 32) | quint64(page);
    if (m_linkCache.contains(key)) return m_linkCache.value(key);
    QVariantList out;
    {
        QMutexLocker l(&m_core->lock);
        const pdfrender::Reply r = m_core->reader.call(QStringLiteral("links"), {{QLatin1String("chapter"), chapter}, {QLatin1String("page"), page}});
        if (!r.ok) return {};
        const QCborArray all = r.result.toArray();
        if (all.size() > 2000) return {};
        for (const QCborValue &v : all) {
            pdfrender::Reader e(v);
            QVariantMap link{{QStringLiteral("x"), e.real("x", -1e6, 1e6)}, {QStringLiteral("y"), e.real("y", -1e6, 1e7)},
                             {QStringLiteral("w"), e.real("w", 0, 1e6)}, {QStringLiteral("h"), e.real("h", 0, 1e6)}};
            if (e.has("uri")) {
                link.insert(QStringLiteral("uri"), e.text("uri", 4000));
            } else {
                link.insert(QStringLiteral("chapter"), int(e.integer("chapter", 0, kMaxChapters)));
                link.insert(QStringLiteral("page"), int(e.integer("page", 0, 20000)));
            }
            if (!e.ok()) {
                m_core->reader.kill(QStringLiteral("a bad answer to links"));
                return {};
            }
            out << link;
        }
    }
    m_linkCache.insert(key, out);
    return out;
}

void BookDocument::search(const QString &text)
{
    if (m_status != QLatin1String("ok") || text.trimmed().isEmpty()) {
        emit searchFinished({}, false);
        return;
    }
    m_searching = true;
    emit searchingChanged();
    QPointer<BookDocument> self(this);
    std::shared_ptr<BookCore> core = m_core;
    const QString needle = text.trimmed().left(400);
    const int chapters = int(m_chapterNames.size());
    (void)QtConcurrent::run([self, core, needle, chapters] {
        QVariantList hits;
        bool more = false;
        {
            QMutexLocker l(&core->lock);
            const pdfrender::Reply r = core->reader.call(QStringLiteral("search"), {{QLatin1String("text"), needle}, {QLatin1String("max"), 500}}, 120000);
            pdfrender::Reader m(r.result);
            for (const QCborValue &v : m.array("hits", 500, true)) {
                pdfrender::Reader h(v);
                QVariantList boxes;
                for (const QCborValue &b : h.array("boxes", 50)) {
                    const QCborArray a = b.toArray();
                    double x = 0, y = 0, w = 0, hh = 0;
                    if (a.size() != 4 || !pdfrender::Reader::realOf(a.at(0), -1e6, 1e6, &x) || !pdfrender::Reader::realOf(a.at(1), -1e6, 1e7, &y)
                        || !pdfrender::Reader::realOf(a.at(2), 0, 1e6, &w) || !pdfrender::Reader::realOf(a.at(3), 0, 1e6, &hh)) {
                        h.fail();
                        break;
                    }
                    boxes << QVariantMap{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("w"), w}, {QStringLiteral("h"), hh}};
                }
                const QVariantMap hit{{QStringLiteral("chapter"), int(h.integer("chapter", 0, chapters - 1))},
                                      {QStringLiteral("page"), int(h.integer("page", 0, 20000))},
                                      {QStringLiteral("char"), h.integer("char", 0, qint64(1) << 40)},
                                      {QStringLiteral("before"), pdfrender::cleanText(h.text("before", 400), 200)},
                                      {QStringLiteral("match"), pdfrender::cleanText(h.text("match", 1000), 400)},
                                      {QStringLiteral("after"), pdfrender::cleanText(h.text("after", 400), 200)},
                                      {QStringLiteral("boxes"), boxes}};
                if (!h.ok()) { m.fail(); break; }
                hits << hit;
            }
            more = m.boolean("more", false, true);
            if (r.ok && !m.ok()) {
                core->reader.kill(QStringLiteral("a bad answer to search"));
                hits.clear();
            }
        }
        QMetaObject::invokeMethod(qApp, [self, hits, more] {
            if (!self) return;
            self->m_searching = false;
            emit self->searchingChanged();
            emit self->searchFinished(hits, more);
        }, Qt::QueuedConnection);
    });
}

int BookDocument::globalPage(int chapter, int page) const
{
    int g = 0;
    for (int i = 0; i < chapter && i < m_pages.size(); ++i) g += m_pages[i];
    return g + qMax(0, page);
}

QVariantMap BookDocument::pageAt(int global) const
{
    int g = qMax(0, global);
    for (int i = 0; i < m_pages.size(); ++i) {
        if (g < m_pages[i]) return {{QStringLiteral("chapter"), i}, {QStringLiteral("page"), g}};
        g -= m_pages[i];
    }
    // Past the end: the last page
    for (int i = int(m_pages.size()) - 1; i >= 0; --i)
        if (m_pages[i] > 0) return {{QStringLiteral("chapter"), i}, {QStringLiteral("page"), m_pages[i] - 1}};
    return {{QStringLiteral("chapter"), 0}, {QStringLiteral("page"), 0}};
}

QString BookDocument::pageSource(int chapter, int page, qreal scale, const QString &paper) const
{
    return QStringLiteral("image://book/%1/%2/%3/%4/%5/%6").arg(m_id).arg(m_revision).arg(chapter).arg(page).arg(qRound(qBound(0.1, double(scale), 8.0) * 1000))
        .arg(paperHex(paper));
}

QString BookDocument::tileSource(int chapter, int page, qreal scale, const QString &paper, int x, int y, int w, int h) const
{
    return pageSource(chapter, page, scale, paper) + QStringLiteral("/%1/%2/%3/%4").arg(x).arg(y).arg(w).arg(h);
}

QString BookDocument::textBetween(int chapter, int page, qint64 from, qint64 to)
{
    QString out;
    int line = -1;
    for (const QVariant &v : words(chapter, page)) {
        const QVariantMap w = v.toMap();
        const qint64 c = w.value(QStringLiteral("c")).toLongLong(), n = w.value(QStringLiteral("n")).toLongLong();
        if (c + n <= from || c >= to) continue;
        if (!out.isEmpty()) out += w.value(QStringLiteral("l")).toInt() != line ? u' ' : u' ';
        line = w.value(QStringLiteral("l")).toInt();
        out += w.value(QStringLiteral("t")).toString();
    }
    return out;
}

// ---- the marks file --------------------------------------------------------------------------

void BookDocument::loadMarks()
{
    QFile f(bookcores::marksPath(m_bookId));
    m_marks = QJsonObject();
    if (f.open(QIODevice::ReadOnly) && f.size() < (16 << 20)) m_marks = QJsonDocument::fromJson(f.readAll()).object();
    if (m_marks.isEmpty()) {
        m_marks.insert(QLatin1String("version"), 1);
        m_marks.insert(QLatin1String("firstRead"), now());
    }
    m_marks.insert(QLatin1String("book"), m_meta.value(QStringLiteral("identifier")).toString());
    m_marks.insert(QLatin1String("sha256"), QString::fromLatin1(m_sha));
    m_marks.insert(QLatin1String("title"), title());
    m_marks.insert(QLatin1String("authors"), QJsonArray::fromStringList(m_meta.value(QStringLiteral("authors")).toStringList()));
    m_marks.insert(QLatin1String("path"), m_path);
    m_marks.insert(QLatin1String("kind"), QStringLiteral("epub"));
    m_marks.insert(QLatin1String("chapters"), int(m_chapterNames.size()));
    m_marks.insert(QLatin1String("lastOpened"), now());
    saveMarks();
}

void BookDocument::saveMarks()
{
    if (m_bookId.isEmpty()) return;
    QDir().mkpath(bookcores::marksDir());
    QSaveFile f(bookcores::marksPath(m_bookId));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(m_marks).toJson(QJsonDocument::Indented));
    f.commit();
}

QJsonObject BookDocument::markOf(int chapter, qint64 character) const
{
    return QJsonObject{{QLatin1String("chapter"), chapter}, {QLatin1String("href"), m_chapterNames.value(chapter)}, {QLatin1String("char"), character}};
}

// A place's chapter in this book: by its file name first, so a book whose
// chapters were counted differently by another engine still finds it
int BookDocument::chapterOf(const QJsonObject &place) const
{
    const QString href = place.value(QLatin1String("href")).toString();
    if (!href.isEmpty()) {
        const int i = int(m_chapterNames.indexOf(href));
        if (i >= 0) return i;
    }
    return qBound(0, place.value(QLatin1String("chapter")).toInt(), qMax(0, int(m_chapterNames.size()) - 1));
}

QVariantMap BookDocument::where() const
{
    const QJsonObject w = m_marks.value(QLatin1String("where")).toObject();
    if (w.isEmpty()) return {};
    QVariantMap out = w.toVariantMap();
    out.insert(QStringLiteral("chapter"), chapterOf(w));
    return out;
}

QVariantMap BookDocument::before() const
{
    const QJsonObject w = m_marks.value(QLatin1String("before")).toObject();
    if (w.isEmpty()) return {};
    QVariantMap out = w.toVariantMap();
    out.insert(QStringLiteral("chapter"), chapterOf(w));
    return out;
}

QVariantList BookDocument::highlights() const
{
    QVariantList out;
    for (const QJsonValue &v : m_marks.value(QLatin1String("marks")).toArray()) {
        QVariantMap m = v.toObject().toVariantMap();
        m.insert(QStringLiteral("chapter"), chapterOf(v.toObject()));
        out << m;
    }
    return out;
}

QVariantList BookDocument::bookmarks() const
{
    QVariantList out;
    for (const QJsonValue &v : m_marks.value(QLatin1String("bookmarks")).toArray()) {
        QVariantMap m = v.toObject().toVariantMap();
        m.insert(QStringLiteral("chapter"), chapterOf(v.toObject()));
        out << m;
    }
    return out;
}

bool BookDocument::finished() const { return m_marks.value(QLatin1String("finished")).toBool(); }
int BookDocument::readSeconds() const { return m_marks.value(QLatin1String("seconds")).toInt(); }

qreal BookDocument::secondsPerPage() const
{
    // Learned from this person's reading of this book (pages turned while
    // reading); before there's enough, a typical pace for the page size
    const double s = m_marks.value(QLatin1String("paceSeconds")).toDouble();
    const double p = m_marks.value(QLatin1String("pacePages")).toDouble();
    const double ref = m_marks.value(QLatin1String("paceArea")).toDouble();
    const double area = m_pageW * m_pageH;
    if (p >= 8 && s > 0) return s / p * (ref > 0 && area > 0 ? area / ref : 1.0);
    return area > 0 ? qBound(20.0, area / 400.0 * 0.35, 240.0) : 60.0;
}

void BookDocument::setWhere(int chapter, qint64 character, qreal progress, int page)
{
    if (m_bookId.isEmpty() || chapter < 0) return;
    QJsonObject w = markOf(chapter, character);
    w.insert(QLatin1String("progress"), qBound(0.0, double(progress), 1.0));
    w.insert(QLatin1String("title"), chapterTitle(chapter));
    if (page >= 0 && m_total > 0) {
        w.insert(QLatin1String("page"), globalPage(chapter, page) + 1);
        w.insert(QLatin1String("pages"), m_total);
        // Minutes left in this chapter and in the book, at this person's pace
        const double pps = secondsPerPage();
        w.insert(QLatin1String("chapterLeft"), int(qMax(0, m_pages.value(chapter) - page - 1) * pps / 60.0 + 0.5));
        w.insert(QLatin1String("bookLeft"), int(qMax(0, m_total - globalPage(chapter, page) - 1) * pps / 60.0 + 0.5));
    }
    w.insert(QLatin1String("when"), now());
    m_marks.insert(QLatin1String("where"), w);
    m_marks.insert(QLatin1String("lastRead"), now());
    if (progress >= 0.999 && !finished()) m_marks.insert(QLatin1String("finished"), true);
    saveMarks();
    emit marksChanged();
}

void BookDocument::rememberBefore(int chapter, qint64 character)
{
    QJsonObject b = markOf(chapter, character);
    b.insert(QLatin1String("when"), now());
    m_marks.insert(QLatin1String("before"), b);
    saveMarks();
    emit marksChanged();
}

void BookDocument::forgetBefore()
{
    if (!m_marks.contains(QLatin1String("before"))) return;
    m_marks.remove(QLatin1String("before"));
    saveMarks();
    emit marksChanged();
}

QString BookDocument::addHighlight(int chapter, qint64 character, qint64 length, const QString &quote, const QString &colour, const QString &note)
{
    if (m_bookId.isEmpty() || length <= 0) return {};
    QJsonObject m = markOf(chapter, character);
    const QString id = newId();
    m.insert(QLatin1String("id"), id);
    m.insert(QLatin1String("length"), length);
    m.insert(QLatin1String("quote"), quote.left(4000));
    m.insert(QLatin1String("colour"), kColours.contains(colour) ? colour : kColours.first());
    m.insert(QLatin1String("note"), note.left(20000));
    m.insert(QLatin1String("created"), now());
    QJsonArray all = m_marks.value(QLatin1String("marks")).toArray();
    all.append(m);
    m_marks.insert(QLatin1String("marks"), all);
    saveMarks();
    emit marksChanged();
    return id;
}

void BookDocument::setHighlightColour(const QString &id, const QString &colour)
{
    QJsonArray all = m_marks.value(QLatin1String("marks")).toArray();
    for (int i = 0; i < all.size(); ++i) {
        QJsonObject m = all[i].toObject();
        if (m.value(QLatin1String("id")).toString() != id) continue;
        m.insert(QLatin1String("colour"), kColours.contains(colour) ? colour : kColours.first());
        m.insert(QLatin1String("changed"), now());
        all[i] = m;
    }
    m_marks.insert(QLatin1String("marks"), all);
    saveMarks();
    emit marksChanged();
}

void BookDocument::setNote(const QString &id, const QString &note)
{
    QJsonArray all = m_marks.value(QLatin1String("marks")).toArray();
    for (int i = 0; i < all.size(); ++i) {
        QJsonObject m = all[i].toObject();
        if (m.value(QLatin1String("id")).toString() != id) continue;
        m.insert(QLatin1String("note"), note.left(20000));
        m.insert(QLatin1String("changed"), now());
        all[i] = m;
    }
    m_marks.insert(QLatin1String("marks"), all);
    saveMarks();
    emit marksChanged();
}

void BookDocument::removeHighlight(const QString &id)
{
    QJsonArray all = m_marks.value(QLatin1String("marks")).toArray();
    for (int i = int(all.size()) - 1; i >= 0; --i)
        if (all[i].toObject().value(QLatin1String("id")).toString() == id) all.removeAt(i);
    m_marks.insert(QLatin1String("marks"), all);
    saveMarks();
    emit marksChanged();
}

QString BookDocument::addBookmark(int chapter, qint64 character, const QString &label)
{
    if (m_bookId.isEmpty()) return {};
    QJsonObject b = markOf(chapter, character);
    const QString id = newId();
    b.insert(QLatin1String("id"), id);
    b.insert(QLatin1String("label"), label.left(300));
    b.insert(QLatin1String("created"), now());
    QJsonArray all = m_marks.value(QLatin1String("bookmarks")).toArray();
    all.append(b);
    m_marks.insert(QLatin1String("bookmarks"), all);
    saveMarks();
    emit marksChanged();
    return id;
}

void BookDocument::removeBookmark(const QString &id)
{
    QJsonArray all = m_marks.value(QLatin1String("bookmarks")).toArray();
    for (int i = int(all.size()) - 1; i >= 0; --i)
        if (all[i].toObject().value(QLatin1String("id")).toString() == id) all.removeAt(i);
    m_marks.insert(QLatin1String("bookmarks"), all);
    saveMarks();
    emit marksChanged();
}

void BookDocument::setFinished(bool on)
{
    m_marks.insert(QLatin1String("finished"), on);
    saveMarks();
    emit marksChanged();
}

void BookDocument::addReading(int seconds, int pagesTurned)
{
    if (m_bookId.isEmpty() || seconds <= 0) return;
    seconds = qMin(seconds, 600);
    m_marks.insert(QLatin1String("seconds"), m_marks.value(QLatin1String("seconds")).toInt() + seconds);
    if (pagesTurned > 0) {
        // The pace, measured at this page size (scaled when the size changes)
        const double area = m_pageW * m_pageH;
        if (m_marks.value(QLatin1String("paceArea")).toDouble() <= 0 && area > 0) m_marks.insert(QLatin1String("paceArea"), area);
        m_marks.insert(QLatin1String("paceSeconds"), m_marks.value(QLatin1String("paceSeconds")).toDouble() + seconds);
        m_marks.insert(QLatin1String("pacePages"), m_marks.value(QLatin1String("pacePages")).toDouble() + pagesTurned);
    }
    // Sessions by day, for the book's own little chart
    QJsonObject days = m_marks.value(QLatin1String("days")).toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    days.insert(today, days.value(today).toInt() + seconds);
    m_marks.insert(QLatin1String("days"), days);
    saveMarks();
    bookcores::addReading(m_bookId, seconds);
    emit marksChanged();
}

QString BookDocument::exportMarkdown(const QString &path) const
{
    QString md = QStringLiteral("# %1\n\n").arg(title());
    if (!author().isEmpty()) md += QStringLiteral("*%1*\n\n").arg(author());
    QVariantList marks = highlights();
    std::sort(marks.begin(), marks.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const int cx = x.value(QStringLiteral("chapter")).toInt(), cy = y.value(QStringLiteral("chapter")).toInt();
        return cx != cy ? cx < cy : x.value(QStringLiteral("char")).toLongLong() < y.value(QStringLiteral("char")).toLongLong();
    });
    int chapter = -1;
    for (const QVariant &v : marks) {
        const QVariantMap m = v.toMap();
        const int c = m.value(QStringLiteral("chapter")).toInt();
        if (c != chapter) {
            md += QStringLiteral("## %1\n\n").arg(chapterTitle(c));
            chapter = c;
        }
        md += QStringLiteral("> %1\n\n").arg(m.value(QStringLiteral("quote")).toString().replace(u'\n', u' '));
        const QString note = m.value(QStringLiteral("note")).toString().trimmed();
        if (!note.isEmpty()) md += note + QStringLiteral("\n\n");
        const QDateTime when = QDateTime::fromString(m.value(QStringLiteral("created")).toString(), Qt::ISODate).toLocalTime();
        md += QStringLiteral("*%1 · %2*\n\n").arg(m.value(QStringLiteral("colour")).toString(), when.date().toString(QStringLiteral("d MMM yyyy")));
    }
    if (marks.isEmpty()) md += tr("No highlights or notes yet.") + u'\n';
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return tr("“%1” couldn’t be written.").arg(QFileInfo(path).fileName());
    f.write(md.toUtf8());
    return f.commit() ? QString() : tr("“%1” couldn’t be written.").arg(QFileInfo(path).fileName());
}

// ---- pages as pictures -------------------------------------------------------------------------

namespace
{
class BookPageResponse : public QQuickImageResponse, public QRunnable
{
  public:
    explicit BookPageResponse(const QString &id) : m_id(id) { setAutoDelete(false); }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }
    void cancel() override { m_cancelled = true; }
    void run() override
    {
        render();
        emit finished();
    }

  private:
    void render()
    {
        const QStringList p = m_id.split(u'/');
        if (p.size() != 6 && p.size() != 10) { m_error = QStringLiteral("bad id"); return; }
        std::shared_ptr<BookCore> core = bookcores::get(p[0].toInt());
        if (!core || m_cancelled) { m_error = QStringLiteral("closed"); return; }
        const int revision = p[1].toInt(), chapter = p[2].toInt(), page = p[3].toInt();
        const double scale = qBound(0.1, p[4].toInt() / 1000.0, 8.0);
        const quint32 paper = p[5].toUInt(nullptr, 16);
        QMutexLocker l(&core->lock);
        if (core->revision != revision) { m_error = QStringLiteral("old layout"); return; }
        if (chapter < 0 || chapter >= core->pages.size() || page < 0 || page >= core->pages[chapter]) { m_error = QStringLiteral("no page"); return; }
        int x = 0, y = 0, w = qMax(1, int(core->pageW * scale + 0.5)), h = qMax(1, int(core->pageH * scale + 0.5));
        if (p.size() == 10) { x = p[6].toInt(); y = p[7].toInt(); w = p[8].toInt(); h = p[9].toInt(); }
        if (x < 0 || y < 0 || w < 1 || h < 1 || w > pdfrender::kMaxSide || h > pdfrender::kMaxSide || qint64(w) * h > pdfrender::kMaxPixels) {
            m_error = QStringLiteral("too big");
            return;
        }
        const QCborMap args{{QLatin1String("chapter"), chapter}, {QLatin1String("page"), page}, {QLatin1String("scale"), scale},
                            {QLatin1String("x"), x}, {QLatin1String("y"), y}, {QLatin1String("w"), w}, {QLatin1String("h"), h},
                            {QLatin1String("bg"), qint64(paper)}};
        QImage image;
        const pdfrender::Reply r = core->reader.render(args, w, h, false, &image, &m_cancelled);
        if (!r.ok || image.isNull()) { m_error = r.error; return; }
        m_image = image;
        QMutexLocker c(&s_cacheLock);
        s_cache.insert(m_id, new QImage(image), qMax<qsizetype>(1, image.sizeInBytes() / 1024));
    }

    QString m_id;
    QImage m_image;
    QString m_error;
    std::atomic<bool> m_cancelled{false};
};

class CachedBookPage : public QQuickImageResponse
{
  public:
    explicit CachedBookPage(const QImage &image) : m_image(image)
    {
        QMetaObject::invokeMethod(this, &QQuickImageResponse::finished, Qt::QueuedConnection);
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }

  private:
    QImage m_image;
};
}

BookPageProvider::BookPageProvider()
{
    // Two at a time: the reader draws one page at a time anyway
    m_pool.setMaxThreadCount(2);
}

QQuickImageResponse *BookPageProvider::requestImageResponse(const QString &id, const QSize &)
{
    {
        QMutexLocker c(&s_cacheLock);
        if (const QImage *hit = s_cache.object(id)) return new CachedBookPage(*hit);
    }
    auto *r = new BookPageResponse(id);
    m_pool.start(r);
    return r;
}

void BookPageProvider::forget(int docId)
{
    const QString prefix = QString::number(docId) + u'/';
    QMutexLocker c(&s_cacheLock);
    for (const QString &k : s_cache.keys())
        if (k.startsWith(prefix)) s_cache.remove(k);
}
