#include "pdfdocument.h"
#ifdef ZIRAH_READER_SCANIMAGING
#include "scanimaging.h"
#endif
#include "client.h"
#include "doccore.h"
#include "pageprovider.h"
#include "pdfops.h"
#include "printservice.h"
#include "scanocr.h"

#include <QCborArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>
#include <QThreadPool>
#include <QTimer>
#include <QtConcurrent>
#include <QTemporaryDir>
#include <QFutureWatcher>
#include <QUuid>

#include <cmath>

using pdfrender::Reader;
using pdfrender::Reply;

namespace
{
QString s_author;
const QString kRedactPrefix = QString::fromLatin1(pdfrender::kRedactPrefix);
constexpr int kUndoLimit = 200;
constexpr int kQuick = pdfrender::kOpenTimeout;
constexpr int kLong = pdfrender::kReshapeTimeout;
// Coordinates from the reader are fractions of the page; anything far
// outside one is nonsense (a page's own boxes may stick out a little)
constexpr double kFar = 1000;
// Page sizes in points: what a PDF may say, and what Zirah Reader uses
constexpr double kMaxPoints = 200000;

QString newId(const QString &prefix = QStringLiteral("zirah-pdf-"))
{
    return prefix + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QVariantMap rectMap(const QRectF &r) { return {{"x", r.x()}, {"y", r.y()}, {"w", r.width()}, {"h", r.height()}}; }
QRectF rectFrom(const QVariantMap &m) { return QRectF(m.value("x").toReal(), m.value("y").toReal(), m.value("w").toReal(), m.value("h").toReal()); }

QVariantMap ok() { return {{"ok", true}}; }
QVariantMap fail(const QString &error) { return {{"ok", false}, {"error", error}}; }

bool isImageFile(const QString &path)
{
    static const QStringList kinds{"png", "jpg", "jpeg", "webp", "bmp", "gif", "tif", "tiff"};
    return kinds.contains(QFileInfo(path).suffix().toLower());
}

QList<int> intList(const QVariantList &list)
{
    QList<int> out;
    for (const QVariant &v : list) out << v.toInt();
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

QCborArray cborInts(const QList<int> &list)
{
    QCborArray a;
    for (int i : list) a << i;
    return a;
}

QString label(const QString &type)
{
    static const QHash<QString, const char *> names{
        {"ink", QT_TRANSLATE_NOOP("PdfDocument", "Drawing")},      {"rect", QT_TRANSLATE_NOOP("PdfDocument", "Rectangle")},
        {"oval", QT_TRANSLATE_NOOP("PdfDocument", "Oval")},        {"line", QT_TRANSLATE_NOOP("PdfDocument", "Line")},
        {"arrow", QT_TRANSLATE_NOOP("PdfDocument", "Arrow")},      {"highlight", QT_TRANSLATE_NOOP("PdfDocument", "Highlight")},
        {"underline", QT_TRANSLATE_NOOP("PdfDocument", "Underline")}, {"strike", QT_TRANSLATE_NOOP("PdfDocument", "Strikethrough")},
        {"squiggly", QT_TRANSLATE_NOOP("PdfDocument", "Squiggle")}, {"note", QT_TRANSLATE_NOOP("PdfDocument", "Note")},
        {"text", QT_TRANSLATE_NOOP("PdfDocument", "Text box")},    {"stamp", QT_TRANSLATE_NOOP("PdfDocument", "Stamp")},
        {"redact", QT_TRANSLATE_NOOP("PdfDocument", "Redaction")}, {"other", QT_TRANSLATE_NOOP("PdfDocument", "Annotation")}};
    return QCoreApplication::translate("PdfDocument", names.value(type, names.value("other")));
}

QVector<QPointF> pointsFrom(const QVariantList &flat)
{
    QVector<QPointF> pts;
    for (int i = 0; i + 1 < flat.size(); i += 2) pts << QPointF(flat[i].toReal(), flat[i + 1].toReal());
    return pts;
}

QVariantList flatFrom(const QVector<QPointF> &pts)
{
    QVariantList flat;
    for (const QPointF &p : pts) flat << p.x() << p.y();
    return flat;
}

// The smallest box around points (which may all be on one line).
QRectF boundsOf(const QVector<QPointF> &pts)
{
    if (pts.isEmpty()) return {};
    qreal x1 = pts[0].x(), y1 = pts[0].y(), x2 = x1, y2 = y1;
    for (const QPointF &p : pts) {
        x1 = qMin(x1, p.x()); y1 = qMin(y1, p.y());
        x2 = qMax(x2, p.x()); y2 = qMax(y2, p.y());
    }
    return QRectF(QPointF(x1, y1), QPointF(x2, y2));
}

// Map a point from one box to another (moving and resizing).
QPointF mapPoint(const QPointF &p, const QRectF &from, const QRectF &to)
{
    const qreal sx = from.width() > 1e-6 ? to.width() / from.width() : 1;
    const qreal sy = from.height() > 1e-6 ? to.height() / from.height() : 1;
    return QPointF(to.x() + (p.x() - from.x()) * sx, to.y() + (p.y() - from.y()) * sy);
}

// A rectangle from the reader: four numbers within reach of the page
bool rectOf(Reader &r, QRectF *out)
{
    const double x = r.real("x", -kFar, kFar), y = r.real("y", -kFar, kFar), w = r.real("w", -kFar, kFar), h = r.real("h", -kFar, kFar);
    *out = QRectF(x, y, w, h);
    return r.ok();
}

// A flat list of coordinates from the reader
bool coordinatesOf(const QCborValue &v, qsizetype maxNumbers, QVariantList *out, qsizetype *budget)
{
    if (!v.isArray()) return false;
    const QCborArray a = v.toArray();
    if (a.size() > maxNumbers || a.size() > *budget) return false;
    *budget -= a.size();
    for (const QCborValue &n : a) {
        double d;
        if (!Reader::realOf(n, -kFar, kFar, &d)) return false;
        *out << d;
    }
    return true;
}

// How big to draw a page so it's at most this many dots per inch, and within the picture limits
double fittingScale(const QSizeF &pt, double dpi)
{
    double scale = dpi / 72.0;
    scale = qMin(scale, pdfrender::kMaxSide / qMax(1.0, qMax(pt.width(), pt.height())));
    scale = qMin(scale, std::sqrt(double(pdfrender::kMaxPixels) / qMax(1.0, pt.width() * pt.height())));
    return scale;
}
}

PdfDocument::PdfDocument(QObject *parent)
    : QObject(parent), m_core(std::make_shared<DocCore>()), m_findToken(std::make_shared<std::atomic<int>>(0))
{
    m_id = cores::add(m_core);
    // Whichever thread notices the reader died (a page render, a search),
    // the document hears it on its own thread
    QPointer<PdfDocument> self(this);
    m_core->reader.setOnDeath([self](int generation) {
        QMetaObject::invokeMethod(qApp, [self, generation] { if (self) self->rendererDied(generation); }, Qt::QueuedConnection);
    });
}

PdfDocument::~PdfDocument()
{
    ++*m_findToken;
    cores::remove(m_id);
    PageProvider::forget(m_id);
}

void PdfDocument::setAuthorName(const QString &name) { s_author = name; }

QString PdfDocument::name() const
{
    if (m_path.isEmpty()) return tr("Untitled.pdf");
    return QFileInfo(m_path).fileName();
}

bool PdfDocument::modified() const { return m_dirtyNew || m_cleanDepth != m_undo.size(); }
QString PdfDocument::undoLabel() const { return m_undo.isEmpty() ? QString() : m_undo.constLast().label; }
QString PdfDocument::redoLabel() const { return m_redo.isEmpty() ? QString() : m_redo.constLast().label; }

void PdfDocument::setStatus(const QString &status, const QString &error)
{
    m_status = status;
    m_error = error;
    emit statusChanged();
}

// ---- the reader -------------------------------------------------------------------

Reply PdfDocument::ask(const QString &op, const QCborMap &args, int timeoutMs, qint64 maxReply)
{
    // A reader that dies says so through the death callback (queued), which
    // puts the document in the error state
    return m_core->reader.call(op, args, timeoutMs, maxReply);
}

void PdfDocument::broken(const QString &what)
{
    m_core->reader.kill(QStringLiteral("%1: an answer that doesn't add up").arg(what));
}

void PdfDocument::rendererDied(int generation)
{
    // An older reader's death, after a new one took over, or already said
    if (generation != m_core->reader.generation() || m_status == QLatin1String("error")) return;
    m_words.clear();
    m_annots.clear();
    PageProvider::forget(m_id);
    setStatus("error", pdfrender::Client::diedMessage());
}

// ---- opening ---------------------------------------------------------------------

bool PdfDocument::load(const QString &path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    if (isImageFile(abs)) {
        const QFileInfo info(abs);
        return loadImages({abs}, info.dir().filePath(info.completeBaseName() + ".pdf"));
    }
    if (!QFileInfo(abs).isFile()) {
        m_path = abs;
        emit pathChanged();
        setStatus("error", tr("“%1” isn't there any more.").arg(QFileInfo(abs).fileName()));
        return false;
    }
    m_path = abs;
    m_untitled = false;
    emit pathChanged();
    // Zirah Reader reads the file; only its bytes go to the reader
    QFile f(abs);
    if (f.size() > pdfrender::kMaxPdfBytes) {
        setStatus("error", tr("“%1” is too big for Zirah Reader.").arg(QFileInfo(abs).fileName()));
        return false;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        setStatus("error", tr("“%1” couldn't be read.").arg(QFileInfo(abs).fileName()));
        return false;
    }
    const QString status = openBytes(f.readAll(), QByteArray());
    if (status == QLatin1String("ok")) {
        afterOpen();
        return true;
    }
    if (status == QLatin1String("password")) setStatus("password");
    else if (status == QLatin1String("error")) setStatus("error", tr("Zirah Reader can't open “%1”: it isn't a PDF.").arg(QFileInfo(abs).fileName()));
    return false;
}

bool PdfDocument::unlock(const QString &password)
{
    if (m_status != QLatin1String("password")) return false;
    const QByteArray pw = password.toUtf8();
    const QString status = readOpenReply(ask(QStringLiteral("unlock"), {{QLatin1String("password"), pw}}));
    if (status != QLatin1String("ok")) return false;
    m_password = pw;
    afterOpen();
    return true;
}

QString PdfDocument::openBytes(const QByteArray &bytes, const QByteArray &password)
{
    if (bytes.size() > pdfrender::kMaxPdfBytes) {
        setStatus("error", tr("The PDF is too big for Zirah Reader."));
        return QStringLiteral("failed");
    }
    // A reader with room for these bytes (a new one if this one is too small, or gone)
    if (!m_core->reader.ensure(bytes.size())) {
        setStatus("error", tr("Zirah Reader's safe reader couldn't start, so the PDF wasn't opened."));
        return QStringLiteral("failed");
    }
    return readOpenReply(ask(QStringLiteral("open"), {{QLatin1String("pdf"), bytes}, {QLatin1String("password"), password}}));
}

// The layout of a document the reader opened, checked, into the members
QString PdfDocument::readOpenReply(const Reply &reply)
{
    if (reply.died) {
        setStatus("error", pdfrender::Client::diedMessage());
        return QStringLiteral("failed");
    }
    if (!reply.ok) {
        setStatus("error", reply.error == QLatin1String("memory") ? tr("The PDF is too big to open.") : tr("The PDF couldn't be read."));
        return QStringLiteral("failed");
    }
    Reader r(reply.result);
    const QString status = r.text("status", 16);
    if (!r.ok() || (status != QLatin1String("ok") && status != QLatin1String("password") && status != QLatin1String("error"))) {
        broken(QStringLiteral("open"));
        setStatus("error", pdfrender::Client::diedMessage());
        return QStringLiteral("failed");
    }
    if (status != QLatin1String("ok")) return status;

    const QCborArray pages = r.array("pages", 1'000'000);
    QVector<QSizeF> sizes;
    QStringList labels;
    sizes.reserve(pages.size());
    for (const QCborValue &v : pages) {
        const QCborArray p = v.toArray();
        double w = 0, h = 0;
        QString pageLabel;
        if (!v.isArray() || p.size() != 3 || !Reader::realOf(p.at(0), -1e12, 1e12, &w) || !Reader::realOf(p.at(1), -1e12, 1e12, &h)
            || !Reader::textOf(p.at(2), 200, &pageLabel)) {
            r.fail();
            break;
        }
        // A page with no size is shown as Letter (as Poppler's missing pages were);
        // an absurd one is held to a size the window can lay out
        sizes << (w > 0 && h > 0 ? QSizeF(qBound(1.0, w, kMaxPoints), qBound(1.0, h, kMaxPoints)) : QSizeF(612, 792));
        labels << pdfrender::cleanText(pageLabel, 200);
    }
    QVariantList outline;
    for (const QCborValue &v : r.array("outline", 20000)) {
        Reader item(v);
        const QString title = item.text("title", 1000);
        const int level = int(item.integer("level", 0, 4));
        int target = int(item.integer("page", -1'000'000, 1'000'000));
        const double top = item.real("top", -1e12, 1e12);
        if (!item.ok()) {
            r.fail();
            break;
        }
        if (target >= sizes.size()) target = -1;
        outline << QVariantMap{{"title", pdfrender::cleanText(title, 1000)}, {"level", level}, {"page", target}, {"top", qBound(0.0, top, 1.0)}};
    }
    const bool forms = r.boolean("forms"), encrypted = r.boolean("encrypted"), isSigned = r.boolean("signed");
    if (!r.ok()) {
        broken(QStringLiteral("open"));
        setStatus("error", pdfrender::Client::diedMessage());
        return QStringLiteral("failed");
    }
    m_sizes = sizes;
    m_labels = labels;
    m_outline = outline;
    m_hasForms = forms;
    m_encrypted = encrypted;
    m_signed = isSigned;
    // Revisions only grow, so pictures of the pages before (cached by QML) are never reused
    m_pageRev = QVector<int>(sizes.size(), m_revision + 1);
    m_core->setSizes(sizes);
    return status;
}

void PdfDocument::afterOpen()
{
    m_words.clear();
    m_annots.clear();
    PageProvider::forget(m_id);
    ++m_layoutRev;
    ++m_revision;
    setStatus("ok");
    emit layoutChanged();
    emit revisionChanged();
    emit modifiedChanged();
}

bool PdfDocument::loadBytes(const QByteArray &bytes, const QString &suggestedPath, bool untitled)
{
    const QString status = openBytes(bytes, QByteArray());
    if (status != QLatin1String("ok")) {
        if (status != QLatin1String("failed")) setStatus("error", tr("The new PDF couldn't be read."));
        return false;
    }
    m_path = suggestedPath;
    m_untitled = untitled;
    m_dirtyNew = untitled;
    emit pathChanged();
    afterOpen();
    return true;
}

bool PdfDocument::reloadBytes(const QByteArray &bytes, const QByteArray &previous)
{
    const QString status = openBytes(bytes, m_password);
    if (status != QLatin1String("ok")) {
        // The reader closed what it had to try these: back to the document as it was
        if (status != QLatin1String("failed") && !previous.isEmpty() && openBytes(previous, m_password) == QLatin1String("ok")) afterOpen();
        return false;
    }
    m_words.clear();
    m_annots.clear();
    m_pendingAppearances.clear();
    PageProvider::forget(m_id);
    ++m_layoutRev;
    ++m_revision;
    emit layoutChanged();
    emit revisionChanged();
    return true;
}

bool PdfDocument::loadImages(const QStringList &paths, const QString &suggestedPath)
{
    QString error;
    const QByteArray bytes = pdfops::fromImages(paths, &error);
    if (bytes.isEmpty()) {
        m_path = suggestedPath;
        emit pathChanged();
        setStatus("error", error.isEmpty() ? tr("No pictures to make a PDF from.") : error);
        return false;
    }
    return loadBytes(bytes, suggestedPath, true);
}

bool PdfDocument::loadCombination(const QVariantList &sources, const QString &suggestedPath)
{
    QList<QByteArray> parts;
    QStringList pictures;
    auto flushPictures = [&] {
        if (pictures.isEmpty()) return;
        parts << pdfops::fromImages(pictures, nullptr);
        pictures.clear();
    };
    for (const QVariant &v : sources) {
        if (auto *other = qobject_cast<PdfDocument *>(v.value<QObject *>())) {
            flushPictures();
            parts << other->currentBytes();
            continue;
        }
        const QString path = v.toString();
        if (isImageFile(path)) { pictures << path; continue; }
        flushPictures();
        QFile f(path);
        if (f.size() > pdfrender::kMaxPdfBytes || !f.open(QIODevice::ReadOnly)) {
            setStatus("error", tr("“%1” couldn't be read.").arg(QFileInfo(path).fileName()));
            return false;
        }
        parts << f.readAll();
    }
    flushPictures();
    parts.removeAll(QByteArray());
    const pdfops::Result r = pdfops::combine(parts);
    if (!r.ok()) {
        m_path = suggestedPath;
        emit pathChanged();
        setStatus("error", r.error);
        return false;
    }
    return loadBytes(r.bytes, suggestedPath, true);
}

bool PdfDocument::loadFolder(const QString &folder)
{
    const QFileInfo fi(folder);
    const QString suggested = fi.absolutePath() + "/" + fi.fileName() + ".pdf";
    const folderdoc::Built built = folderdoc::build(fi.absoluteFilePath());
    m_folder = fi.absoluteFilePath();
    m_folderFiles = built.used;
    m_folderSkipped = built.skipped;
    m_folderNews.clear();
    m_folderSnapshot = folderdoc::snapshot(m_folder);
    watchFolder();
    emit folderChanged();
    if (built.pdf.isEmpty()) {
        m_path = suggested;
        emit pathChanged();
        setStatus("error", built.error);
        return false;
    }
    return loadBytes(built.pdf, suggested, true);
}

bool PdfDocument::refreshFolder()
{
    if (m_folder.isEmpty()) return false;
    m_undo.clear();
    m_redo.clear();
    emit undoChanged();
    return loadFolder(m_folder);
}

// The folder and each of its files are watched; a change becomes a sentence
// ("“04-budget.md” was saved in Project notes.") that the window shows with Refresh.
void PdfDocument::watchFolder()
{
    if (!m_folderWatch) {
        m_folderWatch = new QFileSystemWatcher(this);
        auto changed = [this] {
            // Editors save by writing a new file and renaming it, so look again a moment later
            QTimer::singleShot(400, this, [this] {
                const QList<folderdoc::Entry> now = folderdoc::snapshot(m_folder);
                const QString news = folderdoc::describeChanges(m_folderSnapshot, now, QFileInfo(m_folder).fileName());
                if (news != m_folderNews) { m_folderNews = news; emit folderChanged(); }
                watchFolder();
            });
        };
        connect(m_folderWatch, &QFileSystemWatcher::directoryChanged, this, changed);
        connect(m_folderWatch, &QFileSystemWatcher::fileChanged, this, changed);
    }
    if (!m_folderWatch->files().isEmpty()) m_folderWatch->removePaths(m_folderWatch->files());
    if (!m_folderWatch->directories().isEmpty()) m_folderWatch->removePaths(m_folderWatch->directories());
    if (m_folder.isEmpty()) return;
    QStringList paths{m_folder};
    for (const QString &name : folderdoc::files(m_folder)) paths << QDir(m_folder).filePath(name);
    m_folderWatch->addPaths(paths);
}

QByteArray PdfDocument::currentBytes()
{
    const Reply r = ask(QStringLiteral("bytes"), {}, kLong, pdfrender::kPdfReply);
    if (!r.ok) return {};
    Reader answer(r.result);
    const QByteArray bytes = answer.bytes("pdf", pdfrender::kMaxPdfBytes);
    if (!answer.ok()) {
        broken(QStringLiteral("bytes"));
        return {};
    }
    return bytes;
}

// ---- pages --------------------------------------------------------------------------

QSizeF PdfDocument::pageSize(int page) const { return page >= 0 && page < m_sizes.size() ? m_sizes[page] : QSizeF(612, 792); }

QVariantList PdfDocument::pageSizes() const
{
    QVariantList list;
    for (const QSizeF &s : m_sizes) list << QVariantMap{{"w", s.width()}, {"h", s.height()}};
    return list;
}

int PdfDocument::pageRevision(int page) const { return page >= 0 && page < m_pageRev.size() ? m_pageRev[page] : 0; }

QString PdfDocument::pageLabel(int page) const { return m_labels.value(page); }

void PdfDocument::touchPage(int page)
{
    if (page < 0 || page >= m_pageRev.size()) return;
    ++m_pageRev[page];
    ++m_revision;
    m_annots.remove(page);
    m_pendingAppearances.insert(page);
    emit pageChanged(page);
    emit revisionChanged();
}

void PdfDocument::touchAll()
{
    for (int i = 0; i < m_pageRev.size(); ++i) ++m_pageRev[i];
    m_annots.clear();
    ++m_revision;
    emit revisionChanged();
}

// ---- text --------------------------------------------------------------------------------

const QVector<PdfDocument::Word> &PdfDocument::words(int page)
{
    auto it = m_words.find(page);
    if (it != m_words.end()) return *it;
    QVector<Word> list;
    if (m_status == QLatin1String("ok") && page >= 0 && page < pageCount()) {
        const Reply r = ask(QStringLiteral("words"), {{QLatin1String("page"), page}});
        if (r.ok) {
            Reader answer(r.result);
            const QCborArray words = answer.array("words", 200000);
            int line = 0;
            QRectF prev;
            for (const QCborValue &v : words) {
                const QCborArray w = v.toArray();
                QString text;
                double x, y, ww, hh;
                if (!v.isArray() || w.size() != 6 || !Reader::textOf(w.at(0), 1000, &text) || !Reader::realOf(w.at(1), -kFar, kFar, &x)
                    || !Reader::realOf(w.at(2), -kFar, kFar, &y) || !Reader::realOf(w.at(3), -kFar, kFar, &ww)
                    || !Reader::realOf(w.at(4), -kFar, kFar, &hh) || !w.at(5).isBool()) {
                    answer.fail();
                    break;
                }
                const QRectF rect(x, y, ww, hh);
                if (!list.isEmpty()) {
                    const bool sameLine = qAbs(rect.center().y() - prev.center().y()) < qMax(rect.height(), prev.height()) * 0.55
                                          && rect.left() >= prev.left() - 0.002;
                    if (!sameLine) ++line;
                }
                list.push_back(Word{text, rect, w.at(5).toBool(), line});
                prev = rect;
            }
            if (!answer.ok()) {
                list.clear();
                broken(QStringLiteral("words"));
            }
        }
    }
    return *m_words.insert(page, list);
}

int PdfDocument::wordCount(int page) { return int(words(page).size()); }

int PdfDocument::nearestWord(int page, qreal x, qreal y)
{
    const QVector<Word> &ws = words(page);
    if (ws.isEmpty()) return -1;
    int bestLine = -1;
    qreal bestDy = 1e9;
    for (const Word &w : ws) {
        const qreal dy = (y >= w.rect.top() && y <= w.rect.bottom()) ? 0 : qMin(qAbs(y - w.rect.top()), qAbs(y - w.rect.bottom()));
        if (dy < bestDy - 1e-9) { bestDy = dy; bestLine = w.line; }
    }
    int best = -1;
    qreal bestDx = 1e9;
    for (int i = 0; i < ws.size(); ++i) {
        if (ws[i].line != bestLine) continue;
        const QRectF &r = ws[i].rect;
        const qreal dx = (x >= r.left() && x <= r.right()) ? 0 : qMin(qAbs(x - r.left()), qAbs(x - r.right()));
        if (dx < bestDx) { bestDx = dx; best = i; }
    }
    return best;
}

int PdfDocument::wordAt(int page, qreal x, qreal y)
{
    const QVector<Word> &ws = words(page);
    for (int i = 0; i < ws.size(); ++i)
        if (ws[i].rect.adjusted(-0.002, -0.002, 0.002, 0.002).contains(QPointF(x, y))) return i;
    return -1;
}

QVariantList PdfDocument::selectionRects(int page, int from, int to)
{
    const QVector<Word> &ws = words(page);
    QVariantList out;
    if (ws.isEmpty()) return out;
    if (to < 0 || to >= ws.size()) to = int(ws.size()) - 1;
    from = qBound(0, from, int(ws.size()) - 1);
    if (from > to) std::swap(from, to);
    QRectF current;
    int line = -1;
    for (int i = from; i <= to; ++i) {
        if (ws[i].line != line && !current.isNull()) { out << rectMap(current); current = QRectF(); }
        line = ws[i].line;
        current = current.isNull() ? ws[i].rect : current.united(ws[i].rect);
    }
    if (!current.isNull()) out << rectMap(current);
    return out;
}

QString PdfDocument::selectionText(int startPage, int startWord, int endPage, int endWord)
{
    // endWord -1 means "to the end of the page", not a selection made backwards
    if (startPage > endPage || (startPage == endPage && endWord >= 0 && startWord > endWord)) {
        std::swap(startPage, endPage);
        std::swap(startWord, endWord);
    }
    QString text;
    for (int p = startPage; p <= endPage && p < pageCount(); ++p) {
        const QVector<Word> &ws = words(p);
        const int from = p == startPage ? qMax(0, startWord) : 0;
        const int to = (p == endPage && endWord >= 0) ? qMin(endWord, int(ws.size()) - 1) : int(ws.size()) - 1;
        if (p != startPage && !text.isEmpty()) text += "\n\n";
        for (int i = from; i <= to; ++i) {
            text += ws[i].text;
            if (i < to) text += ws[i + 1].line != ws[i].line ? QStringLiteral("\n") : (ws[i].spaceAfter ? QStringLiteral(" ") : QString());
        }
    }
    return text;
}

QString PdfDocument::pageText(int page) { return selectionText(page, 0, page, -1); }

QVariantList PdfDocument::links(int page)
{
    QVariantList out;
    if (m_status != QLatin1String("ok") || page < 0 || page >= pageCount()) return out;
    const Reply r = ask(QStringLiteral("links"), {{QLatin1String("page"), page}});
    if (!r.ok) return out;
    Reader answer(r.result);
    for (const QCborValue &v : answer.array("links", 10000)) {
        Reader link(v);
        QRectF rect;
        rectOf(link, &rect);
        const QString kind = link.text("kind", 8);
        QVariantMap m = rectMap(rect);
        if (kind == QLatin1String("page")) {
            const int target = int(link.integer("page", -1'000'000, 1'000'000));
            const double top = link.real("top", -1e12, 1e12);
            if (link.ok() && (target < 0 || target >= pageCount())) continue;   // a link to nowhere
            m["kind"] = "page";
            m["page"] = target;
            m["top"] = qBound(0.0, top, 1.0);
        } else if (kind == QLatin1String("url")) {
            m["kind"] = "url";
            m["url"] = link.text("url", 8000);
        } else {
            link.fail();
        }
        if (!link.ok()) {
            broken(QStringLiteral("links"));
            return {};
        }
        out << m;
    }
    if (!answer.ok()) {
        broken(QStringLiteral("links"));
        return {};
    }
    return out;
}

int PdfDocument::find(const QString &text, bool matchCase, bool wholeWords)
{
    const int token = ++*m_findToken;
    if (text.isEmpty()) {
        if (m_searching) { m_searching = false; emit searchingChanged(); }
        return token;
    }
    m_searching = true;
    emit searchingChanged();
    std::shared_ptr<DocCore> core = m_core;
    std::shared_ptr<std::atomic<int>> current = m_findToken;
    QPointer<PdfDocument> self(this);
    const int pages = pageCount();
    auto post = [self, token](const QVariantList &batch, bool done) {
        QMetaObject::invokeMethod(qApp, [self, token, batch, done] {
            if (!self || token != self->m_findToken->load()) return;
            if (done) { self->m_searching = false; emit self->searchingChanged(); }
            emit self->found(token, batch, done);
        }, Qt::QueuedConnection);
    };
    // A few pages at a time, so drawing pages gets its turn in between
    QThreadPool::globalInstance()->start([core, current, token, text, matchCase, wholeWords, pages, post] {
        QVariantList batch;
        constexpr int kChunk = 8;
        for (int from = 0; from < pages; from += kChunk) {
            if (current->load() != token) return;
            const int to = qMin(pages - 1, from + kChunk - 1);
            const Reply r = core->reader.call(QStringLiteral("search"), {{QLatin1String("from"), from}, {QLatin1String("to"), to},
                                                                         {QLatin1String("text"), text}, {QLatin1String("matchCase"), matchCase},
                                                                         {QLatin1String("wholeWords"), wholeWords}});
            if (!r.ok) break;
            Reader answer(r.result);
            bool good = true;
            for (const QCborValue &v : answer.array("matches", 20000)) {
                const QCborArray m = v.toArray();
                qint64 page;
                double x, y, w, h;
                if (!v.isArray() || m.size() != 5 || !Reader::integerOf(m.at(0), from, to, &page) || !Reader::realOf(m.at(1), -kFar, kFar, &x)
                    || !Reader::realOf(m.at(2), -kFar, kFar, &y) || !Reader::realOf(m.at(3), -kFar, kFar, &w) || !Reader::realOf(m.at(4), -kFar, kFar, &h)) {
                    good = false;
                    break;
                }
                batch << QVariantMap{{"page", int(page)}, {"x", x}, {"y", y}, {"w", w}, {"h", h}};
            }
            if (!good || !answer.ok()) {
                core->reader.kill(QStringLiteral("search: an answer that doesn't add up"));
                break;
            }
            if (batch.size() >= 200 || (to % 20 >= 20 - kChunk && !batch.isEmpty())) { post(batch, false); batch.clear(); }
        }
        if (current->load() == token) post(batch, true);
    });
    return token;
}

void PdfDocument::stopFind()
{
    ++*m_findToken;
    if (m_searching) { m_searching = false; emit searchingChanged(); }
}

// ---- annotations ------------------------------------------------------------------------

int PdfDocument::pageOfAnnotation(const QString &id)
{
    for (int i = 0; i < pageCount(); ++i)
        for (const QVariant &v : annotations(i))
            if (v.toMap().value("id").toString() == id) return i;
    return -1;
}

// One annotation from the reader, checked, as the spec QML and undo use
QVariantMap PdfDocument::specFrom(const QCborValue &value, int page, bool *good) const
{
    static const QStringList types{"ink", "rect", "oval", "line", "arrow", "highlight", "underline", "strike", "squiggly",
                                   "note", "text", "stamp", "redact", "other"};
    Reader r(value);
    QRectF box;
    rectOf(r, &box);
    QVariantMap m = rectMap(box);
    const QString id = r.text("id", 200);
    const QString type = r.text("type", 16);
    if (r.integer("page", page, page) != page || !types.contains(type)) r.fail();
    m["id"] = id;
    m["page"] = page;
    QString color = r.text("color", 16);
    if (!color.isEmpty() && !QColor::isValidColorName(color)) color.clear();
    m["color"] = color;
    m["opacity"] = qBound(0.0, r.real("opacity", -1e12, 1e12), 1.0);
    m["width"] = qBound(0.0, r.real("width", -1e12, 1e12), 1000.0);
    m["contents"] = r.text("contents", 100000);
    m["author"] = pdfrender::cleanText(r.text("author", 500), 500);
    const qint64 date = r.integer("date", -(qint64(1) << 50), qint64(1) << 50, 0, true);
    m["date"] = r.has("date") ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(date).toLocalTime(), QLocale::ShortFormat) : QString();
    qsizetype budget = 1'000'000;   // coordinates in one annotation
    if (type == QLatin1String("ink")) {
        QVariantList paths;
        for (const QCborValue &p : r.array("paths", 10000)) {
            QVariantList flat;
            if (!coordinatesOf(p, 200000, &flat, &budget)) { r.fail(); break; }
            paths << QVariant(flat);
        }
        m["paths"] = paths;
    } else if (type == QLatin1String("line") || type == QLatin1String("arrow") || r.has("points")) {
        QVariantList flat;
        if (!coordinatesOf(r.map().value(QLatin1String("points")), 1000, &flat, &budget)) r.fail();
        m["points"] = flat;
    }
    if (r.has("quads")) {
        QVariantList quads;
        for (const QCborValue &q : r.array("quads", 10000)) {
            Reader qr(q);
            QRectF qbox;
            if (!rectOf(qr, &qbox)) { r.fail(); break; }
            quads << QVariant(rectMap(qbox));
        }
        m["quads"] = quads;
    }
    if (r.has("fontSize")) m["fontSize"] = qBound(1.0, r.real("fontSize", -1e12, 1e12), 1000.0);
    m["type"] = type;
    m["label"] = type == "stamp" && id.startsWith(QStringLiteral("zirah-pdf-sig-")) ? tr("Signature") : label(type);
    static const QStringList movable{"ink", "rect", "oval", "line", "arrow", "note", "text", "stamp", "redact"};
    m["editable"] = movable.contains(type);
    *good = r.ok();
    return m;
}

QVariantList PdfDocument::annotations(int page)
{
    auto it = m_annots.find(page);
    if (it != m_annots.end()) return *it;
    QVariantList list;
    if (m_status == QLatin1String("ok") && page >= 0 && page < pageCount()) {
        const Reply r = ask(QStringLiteral("annotations"), {{QLatin1String("page"), page}});
        if (!r.ok) return list;   // not cached: asked again once the reader answers
        Reader answer(r.result);
        bool good = true;
        for (const QCborValue &v : answer.array("annotations", 5000)) {
            list << specFrom(v, page, &good);
            if (!good) break;
        }
        if (!good || !answer.ok()) {
            broken(QStringLiteral("annotations"));
            return {};
        }
    }
    m_annots.insert(page, list);
    return list;
}

QVariantList PdfDocument::comments()
{
    QVariantList out;
    for (int i = 0; i < pageCount(); ++i) {
        const QVariantList list = annotations(i);
        for (const QVariant &v : list) {
            QVariantMap m = v.toMap();
            const QString type = m.value("type").toString();
            if (type == "highlight" || type == "underline" || type == "strike" || type == "squiggly") {
                QRectF all;
                for (const QVariant &q : m.value("quads").toList()) all = all.isNull() ? rectFrom(q.toMap()) : all.united(rectFrom(q.toMap()));
                if (!all.isNull()) {
                    const Reply r = ask(QStringLiteral("textIn"), {{QLatin1String("page"), i}, {QLatin1String("x"), all.x()}, {QLatin1String("y"), all.y()},
                                                                   {QLatin1String("w"), all.width()}, {QLatin1String("h"), all.height()}});
                    if (r.ok) {
                        Reader answer(r.result);
                        const QString quote = answer.text("text", 100000);
                        if (answer.ok()) m["quote"] = quote.simplified();
                        else broken(QStringLiteral("textIn"));
                    }
                }
            }
            out << m;
        }
    }
    return out;
}

bool PdfDocument::recreatable(const QVariantMap &spec) const
{
    static const QStringList kinds{"ink", "rect", "oval", "line", "arrow", "highlight", "underline", "strike", "squiggly", "note", "text", "redact"};
    const QString type = spec.value("type").toString();
    return kinds.contains(type) || (type == "stamp" && m_stampImages.contains(spec.value("id").toString()));
}

QString PdfDocument::addFromSpec(int page, QVariantMap spec, const QImage &stamp, const QString &opLabel)
{
    if (page < 0 || page >= pageCount()) return {};
    const QString type = spec.value("type").toString();
    if (spec.value("id").toString().isEmpty())
        spec["id"] = newId(type == "redact" ? kRedactPrefix : (type == "stamp" ? QStringLiteral("zirah-pdf-sig-") : QStringLiteral("zirah-pdf-")));
    // Bounding boxes for strokes, from their points, with room for the pen.
    const QSizeF size = pageSize(page);
    if (type == "ink" || type == "line" || type == "arrow") {
        QVector<QPointF> all;
        const QVariantList groups = type == "ink" ? spec.value("paths").toList() : QVariantList{spec.value("points")};
        for (const QVariant &g : groups) all += pointsFrom(g.toList());
        QRectF box = boundsOf(all);
        const qreal pad = (spec.value("width", 2).toReal() / 2 + (type == "arrow" ? 10 : 2));
        box.adjust(-pad / size.width(), -pad / size.height(), pad / size.width(), pad / size.height());
        spec["x"] = box.x(); spec["y"] = box.y(); spec["w"] = box.width(); spec["h"] = box.height();
    } else if (type == "note") {
        spec["w"] = 22 / size.width();
        spec["h"] = 22 / size.height();
    }
    // What the reader writes into the annotation: who made it, and a redaction's words
    if (spec.value("author").toString().isEmpty()) spec["author"] = s_author;
    if (type == "redact" && !spec.contains("contents")) spec["contents"] = tr("Marked for redaction");
    const QString id = spec.value("id").toString();
    QCborMap args{{QLatin1String("page"), page}, {QLatin1String("spec"), QCborMap::fromVariantMap(spec)}};
    if (!stamp.isNull()) args.insert(QLatin1String("stamp"), pdfrender::imageMap(stamp));
    if (!ask(QStringLiteral("addAnnotation"), args).ok) return {};
    if (!stamp.isNull()) m_stampImages.insert(id, stamp);
    touchPage(page);
    if (!opLabel.isEmpty()) {
        Op op;
        op.kind = Op::Add;
        op.label = opLabel;
        op.page = page;
        op.id = id;
        op.after = annotation(id);
        if (op.after.isEmpty()) op.after = spec;
        op.image = stamp;
        push(op);
    }
    return id;
}

QString PdfDocument::addAnnotation(int page, const QVariantMap &spec)
{
    return addFromSpec(page, spec, QImage(), tr("Add %1").arg(label(spec.value("type").toString())));
}

QString PdfDocument::markText(int startPage, int startWord, int endPage, int endWord, const QString &type, const QString &color)
{
    if (startPage > endPage || (startPage == endPage && startWord > endWord)) {
        std::swap(startPage, endPage);
        std::swap(startWord, endWord);
    }
    QString first;
    for (int p = startPage; p <= endPage; ++p) {
        const QVariantList rects = selectionRects(p, p == startPage ? startWord : 0, p == endPage ? endWord : -1);
        if (rects.isEmpty()) continue;
        QRectF box;
        for (const QVariant &r : rects) box = box.isNull() ? rectFrom(r.toMap()) : box.united(rectFrom(r.toMap()));
        QVariantMap spec = rectMap(box);
        spec["type"] = type;
        spec["quads"] = rects;
        spec["color"] = color;
        const QString id = addFromSpec(p, spec, QImage(), tr("Add %1").arg(label(type)));
        if (first.isEmpty()) first = id;
    }
    return first;
}

QString PdfDocument::addStamp(int page, const QString &imagePath, qreal x, qreal y, qreal w)
{
    QImageReader reader(imagePath);
    const QImage image = reader.read();
    if (image.isNull() || page < 0 || page >= pageCount()) return {};
    const QSizeF size = pageSize(page);
    const qreal h = w * size.width() * image.height() / qMax(1, image.width()) / size.height();
    QVariantMap spec{{"type", "stamp"}, {"x", qBound(0.0, x - w / 2, 1 - w)}, {"y", qBound(0.0, y - h / 2, qMax(0.0, 1 - h))}, {"w", w}, {"h", h}};
    return addFromSpec(page, spec, image, tr("Add Signature"));
}

QVariantMap PdfDocument::annotation(const QString &id)
{
    for (int i = 0; i < pageCount(); ++i)
        for (const QVariant &v : annotations(i))
            if (v.toMap().value("id").toString() == id) return v.toMap();
    return {};
}

void PdfDocument::setAnnotationRect(const QString &id, qreal x, qreal y, qreal w, qreal h)
{
    const QVariantMap before = annotation(id);
    if (before.isEmpty() || !before.value("editable").toBool()) return;
    const QRectF from = rectFrom(before), to(x, y, qMax(0.002, w), qMax(0.002, h));
    QVariantMap after = before;
    after["x"] = to.x(); after["y"] = to.y(); after["w"] = to.width(); after["h"] = to.height();
    const QString type = before.value("type").toString();
    if (type == "ink") {
        QVariantList paths;
        for (const QVariant &p : before.value("paths").toList()) {
            QVector<QPointF> pts = pointsFrom(p.toList());
            for (QPointF &pt : pts) pt = mapPoint(pt, from, to);
            paths << QVariant(flatFrom(pts));
        }
        after["paths"] = paths;
    } else if (type == "line" || type == "arrow") {
        QVector<QPointF> pts = pointsFrom(before.value("points").toList());
        for (QPointF &pt : pts) pt = mapPoint(pt, from, to);
        after["points"] = flatFrom(pts);
    } else if (type == "note") {
        after["w"] = before.value("w");
        after["h"] = before.value("h");
    }
    Op op;
    op.kind = Op::Change;
    op.label = from.size() == to.size() ? tr("Move %1").arg(before.value("label").toString()) : tr("Resize %1").arg(before.value("label").toString());
    op.page = before.value("page").toInt();
    op.id = id;
    op.before = before;
    op.after = after;
    apply(op, true);
    push(op);
}

void PdfDocument::setAnnotationColor(const QString &id, const QString &color)
{
    const QVariantMap before = annotation(id);
    if (before.isEmpty() || before.value("type") == "redact" || before.value("color") == color) return;
    QVariantMap after = before;
    after["color"] = color;
    Op op;
    op.kind = Op::Change;
    op.label = tr("Change Colour");
    op.page = before.value("page").toInt();
    op.id = id;
    op.before = before;
    op.after = after;
    apply(op, true);
    push(op);
}

void PdfDocument::setAnnotationWidth(const QString &id, qreal width)
{
    const QVariantMap before = annotation(id);
    if (before.isEmpty() || qFuzzyCompare(before.value("width").toReal(), width)) return;
    QVariantMap after = before;
    after["width"] = width;
    Op op;
    op.kind = Op::Change;
    op.label = tr("Change Line Width");
    op.page = before.value("page").toInt();
    op.id = id;
    op.before = before;
    op.after = after;
    apply(op, true);
    push(op);
}

void PdfDocument::setAnnotationContents(const QString &id, const QString &text)
{
    const QVariantMap before = annotation(id);
    if (before.isEmpty() || before.value("contents").toString() == text) return;
    QVariantMap after = before;
    after["contents"] = text;
    Op op;
    op.kind = Op::Change;
    op.label = tr("Edit Comment");
    op.page = before.value("page").toInt();
    op.id = id;
    op.before = before;
    op.after = after;
    apply(op, true);
    push(op);
}

void PdfDocument::removeAnnotation(const QString &id)
{
    const QVariantMap before = annotation(id);
    if (before.isEmpty()) return;
    const int page = before.value("page").toInt();
    Op op;
    op.label = tr("Delete %1").arg(before.value("label").toString());
    op.page = page;
    op.id = id;
    op.before = before;
    op.image = m_stampImages.value(id);
    if (recreatable(before)) {
        op.kind = Op::Remove;
        apply(op, true);
    } else {
        // Kinds Zirah Reader can't draw again exactly: keep the whole file instead.
        op.kind = Op::Snapshot;
        op.bytesBefore = currentBytes();
        ask(QStringLiteral("removeAnnotation"), {{QLatin1String("page"), page}, {QLatin1String("id"), id}});
        touchPage(page);
        op.bytesAfter = currentBytes();
    }
    push(op);
}

// ---- forms ----------------------------------------------------------------------------------

QVariantList PdfDocument::formFields(int page)
{
    QVariantList out;
    if (m_status != QLatin1String("ok") || page < 0 || page >= pageCount()) return out;
    const Reply r = ask(QStringLiteral("formFields"), {{QLatin1String("page"), page}});
    if (!r.ok) return out;
    Reader answer(r.result);
    for (const QCborValue &v : answer.array("fields", 5000)) {
        Reader f(v);
        QRectF rect;
        rectOf(f, &rect);
        QVariantMap m = rectMap(rect);
        m["id"] = int(f.integer("id", INT_MIN, INT_MAX));
        m["name"] = pdfrender::cleanText(f.text("name", 500), 500);
        m["readOnly"] = f.boolean("readOnly");
        const QString kind = f.text("kind", 16);
        m["kind"] = kind;
        if (kind == QLatin1String("radio") || kind == QLatin1String("check")) {
            m["checked"] = f.boolean("checked");
        } else if (kind == QLatin1String("text")) {
            m["value"] = f.text("value", 100000);
            m["multiline"] = f.boolean("multiline");
            m["password"] = f.boolean("password");
            m["maxLength"] = int(f.integer("maxLength", INT_MIN, INT_MAX));
            m["fontSize"] = qBound(0.0, f.real("fontSize", -1e12, 1e12), 1000.0);
        } else if (kind == QLatin1String("choice")) {
            QStringList choices;
            for (const QCborValue &c : f.array("choices", 5000)) {
                QString choice;
                if (!Reader::textOf(c, 1000, &choice)) { f.fail(); break; }
                choices << choice;
            }
            m["choices"] = choices;
            m["current"] = int(f.integer("current", -1, qMax<qsizetype>(-1, choices.size() - 1)));
            m["value"] = f.text("value", 100000);
        } else if (kind != QLatin1String("signature")) {
            f.fail();
        }
        if (!f.ok()) {
            broken(QStringLiteral("formFields"));
            return {};
        }
        out << m;
    }
    if (!answer.ok()) {
        broken(QStringLiteral("formFields"));
        return {};
    }
    return out;
}

QVariantMap PdfDocument::setFieldValue(int page, int fieldId, const QVariant &value, bool record)
{
    if (page < 0 || page >= pageCount()) return fail(QString());
    const Reply r = ask(QStringLiteral("setField"), {{QLatin1String("page"), page}, {QLatin1String("field"), fieldId},
                                                     {QLatin1String("value"), QCborValue::fromVariant(value)}});
    if (!r.ok) return fail(QString());
    // What it was, of the field's own kind
    const QCborValue b = Reader(r.result).map().value(QLatin1String("before"));
    QVariant before;
    bool same = false;
    if (b.isString() && b.toString().size() <= 1'000'000) {
        before = b.toString();
        same = before.toString() == value.toString();
    } else if (b.isBool()) {
        before = b.toBool();
        same = before.toBool() == value.toBool();
    } else if (b.isInteger() && b.toInteger() >= -1 && b.toInteger() <= INT_MAX) {
        before = int(b.toInteger());
        same = before.toInt() == value.toInt();
    } else {
        broken(QStringLiteral("setField"));
        return fail(QString());
    }
    if (same) return ok();
    touchPage(page);
    if (record) {
        Op op;
        op.kind = Op::Field;
        op.label = tr("Fill In Field");
        op.page = page;
        op.fieldId = fieldId;
        op.before = {{"value", before}};
        op.after = {{"value", value}};
        push(op);
    }
    return ok();
}

void PdfDocument::setFieldText(int page, int fieldId, const QString &text) { setFieldValue(page, fieldId, text, true); }
void PdfDocument::setFieldChecked(int page, int fieldId, bool checked) { setFieldValue(page, fieldId, checked, true); }
void PdfDocument::setFieldChoice(int page, int fieldId, int choice) { setFieldValue(page, fieldId, choice, true); }

// ---- undo ------------------------------------------------------------------------------------

void PdfDocument::push(Op op)
{
    if (m_cleanDepth > m_undo.size()) m_cleanDepth = -1;   // the saved state was undone and replaced
    m_undo << op;
    m_redo.clear();
    while (m_undo.size() > kUndoLimit) {
        m_undo.removeFirst();
        m_cleanDepth = m_cleanDepth > 0 ? m_cleanDepth - 1 : -1;
    }
    emit undoChanged();
    emit modifiedChanged();
}

void PdfDocument::apply(const Op &op, bool forward)
{
    auto removeId = [&](const QString &id, int page) {
        ask(QStringLiteral("removeAnnotation"), {{QLatin1String("page"), page}, {QLatin1String("id"), id}});
        touchPage(page);
    };
    switch (op.kind) {
    case Op::Add:
        if (forward) addFromSpec(op.page, op.after, op.image, QString());
        else removeId(op.id, op.page);
        break;
    case Op::Remove:
        if (forward) removeId(op.id, op.page);
        else addFromSpec(op.page, op.before, op.image, QString());
        break;
    case Op::Change:
        ask(QStringLiteral("changeAnnotation"), {{QLatin1String("page"), op.page}, {QLatin1String("id"), op.id},
                                                 {QLatin1String("spec"), QCborMap::fromVariantMap(forward ? op.after : op.before)}});
        touchPage(op.page);
        break;
    case Op::Field:
        setFieldValue(op.page, op.fieldId, (forward ? op.after : op.before).value("value"), false);
        break;
    case Op::Snapshot:
        reloadBytes(forward ? op.bytesAfter : op.bytesBefore, forward ? op.bytesBefore : op.bytesAfter);
        break;
    }
}

void PdfDocument::undo()
{
    if (m_undo.isEmpty()) return;
    Op op = m_undo.takeLast();
    apply(op, false);
    m_redo << op;
    emit undoChanged();
    emit modifiedChanged();
}

void PdfDocument::redo()
{
    if (m_redo.isEmpty()) return;
    Op op = m_redo.takeLast();
    apply(op, true);
    m_undo << op;
    emit undoChanged();
    emit modifiedChanged();
}

// ---- reshaping pages ------------------------------------------------------------------------

QVariantMap PdfDocument::reshape(const QString &opLabel, const std::function<QByteArray(const QByteArray &, QString *)> &change)
{
    generatePendingAppearances();
    const QByteArray before = currentBytes();
    if (before.isEmpty()) return fail(tr("The document couldn't be read."));
    QString error;
    const QByteArray after = change(before, &error);
    if (after.isEmpty()) return fail(error.isEmpty() ? tr("That didn't work.") : error);
    if (!reloadBytes(after, before)) return fail(tr("The changed document couldn't be read."));
    Op op;
    op.kind = Op::Snapshot;
    op.label = opLabel;
    op.bytesBefore = before;
    op.bytesAfter = after;
    push(op);
    return ok();
}

QVariantMap PdfDocument::rotatePages(const QVariantList &pages, int degrees)
{
    const QList<int> list = intList(pages);
    if (list.isEmpty()) return fail(tr("Choose pages first."));
    return reshape(list.size() == 1 ? tr("Rotate Page") : tr("Rotate Pages"), [&](const QByteArray &pdf, QString *error) {
        const pdfops::Result r = pdfops::rotate(pdf, m_password, list, degrees);
        *error = r.error;
        return r.bytes;
    });
}

QVariantMap PdfDocument::deletePages(const QVariantList &pages)
{
    const QList<int> list = intList(pages);
    if (list.isEmpty()) return fail(tr("Choose pages first."));
    if (list.size() >= pageCount()) return fail(tr("A PDF needs at least one page."));
    QList<int> order;
    for (int i = 0; i < pageCount(); ++i)
        if (!list.contains(i)) order << i;
    return reshape(list.size() == 1 ? tr("Delete Page") : tr("Delete Pages"), [&](const QByteArray &pdf, QString *error) {
        const pdfops::Result r = pdfops::reorder(pdf, m_password, order);
        *error = r.error;
        return r.bytes;
    });
}

QVariantMap PdfDocument::duplicatePages(const QVariantList &pages)
{
    const QList<int> list = intList(pages);
    if (list.isEmpty()) return fail(tr("Choose pages first."));
    QList<int> order;
    for (int i = 0; i < pageCount(); ++i) {
        order << i;
        if (list.contains(i)) order << i;
    }
    return reshape(list.size() == 1 ? tr("Duplicate Page") : tr("Duplicate Pages"), [&](const QByteArray &pdf, QString *error) {
        const pdfops::Result r = pdfops::reorder(pdf, m_password, order);
        *error = r.error;
        return r.bytes;
    });
}

QVariantMap PdfDocument::movePages(const QVariantList &pages, int before)
{
    const QList<int> list = intList(pages);
    if (list.isEmpty()) return fail(QString());
    QList<int> rest, order;
    for (int i = 0; i < pageCount(); ++i)
        if (!list.contains(i)) rest << i;
    // Where `before` lands once the moved pages are out of the way
    int at = 0;
    for (int i = 0; i < before && i < pageCount(); ++i)
        if (!list.contains(i)) ++at;
    order = rest.mid(0, at) + list + rest.mid(at);
    bool same = true;
    for (int i = 0; i < order.size(); ++i) same = same && order[i] == i;
    if (same) return ok();
    return reshape(list.size() == 1 ? tr("Move Page") : tr("Move Pages"), [&](const QByteArray &pdf, QString *error) {
        const pdfops::Result r = pdfops::reorder(pdf, m_password, order);
        *error = r.error;
        return r.bytes;
    });
}

QVariantMap PdfDocument::insertFiles(const QStringList &paths, int at)
{
    if (paths.isEmpty()) return fail(QString());
    QList<QByteArray> parts;
    QStringList pictures;
    for (const QString &path : paths) {
        if (isImageFile(path)) { pictures << path; continue; }
        QFile f(path);
        if (f.size() > pdfrender::kMaxPdfBytes || !f.open(QIODevice::ReadOnly)) return fail(tr("“%1” couldn't be read.").arg(QFileInfo(path).fileName()));
        parts << f.readAll();
    }
    if (!pictures.isEmpty()) parts << pdfops::fromImages(pictures, nullptr);
    parts.removeAll(QByteArray());
    if (parts.isEmpty()) return fail(tr("There was nothing to insert."));
    QByteArray other = parts.first();
    if (parts.size() > 1) {
        const pdfops::Result c = pdfops::combine(parts);
        if (!c.ok()) return fail(c.error);
        other = c.bytes;
    }
    return reshape(tr("Insert Pages"), [&](const QByteArray &pdf, QString *error) {
        const pdfops::Result r = pdfops::insert(pdf, m_password, other, at);
        *error = r.error;
        return r.bytes;
    });
}

QVariantMap PdfDocument::insertScanned(const QString &path, const QString &where, int page)
{
    const int count = pageCount();
    if (page < 1 || page > count) return fail(tr("That page isn't in this PDF any more."));
    QFile f(path);
    if (f.size() > pdfrender::kMaxPdfBytes || !f.open(QIODevice::ReadOnly)) return fail(tr("The scanned pages couldn't be read."));
    const QByteArray other = f.readAll();
    QString error;
    const int added = pdfops::pageCount(other, {}, &error);
    if (added < 1) return fail(error.isEmpty() ? tr("The scanned pages couldn't be read.") : error);
    const bool instead = where == QLatin1String("instead");
    // The index the new pages go before
    const int at = where == QLatin1String("after") ? page : page - 1;
    return reshape(added == 1 ? tr("Put In Scanned Page") : tr("Put In Scanned Pages"), [&](const QByteArray &pdf, QString *err) {
        pdfops::Result r = pdfops::insert(pdf, m_password, other, at);
        if (r.ok() && instead) {
            // The page they replace now comes right after them
            QList<int> order;
            for (int i = 0; i < count + added; ++i)
                if (i != at + added) order << i;
            r = pdfops::reorder(r.bytes, m_password, order);
        }
        *err = r.error;
        return r.ok() ? r.bytes : QByteArray();
    });
}

QVariantMap PdfDocument::straightenPage(int page, double degrees, bool fillCorners)
{
    if (page < 0 || page >= pageCount()) return fail(tr("Choose a page first."));
    if (qAbs(degrees) < 0.05) return ok();
    return reshape(tr("Straighten Page"), [&](const QByteArray &pdf, QString *error) {
        const pdfops::Result r = pdfops::straighten(pdf, m_password, page, degrees, fillCorners);
        *error = r.error;
        return r.bytes;
    });
}

double PdfDocument::coverScale(int page, double degrees) const
{
    return pdfops::coverScale(page >= 0 && page < m_sizes.size() ? m_sizes.at(page) : QSizeF(612, 792), degrees);
}

QVariant PdfDocument::measuredAngle(int page)
{
    if (m_status != QLatin1String("ok") || page < 0 || page >= pageCount()) return {};
    // As shown (rotation and crop), about 1000 px on the long side: enough for
    // the lines of text, quick to measure.
    const QSizeF pt = pageSize(page);
    const double scale = 1000.0 / qMax(1.0, qMax(pt.width(), pt.height()));
    const int w = qMax(1, int(pt.width() * scale + 0.5)), h = qMax(1, int(pt.height() * scale + 0.5));
    QImage image;
    const Reply r = m_core->reader.render({{QLatin1String("page"), page}, {QLatin1String("scale"), scale}, {QLatin1String("x"), 0},
                                          {QLatin1String("y"), 0}, {QLatin1String("w"), w}, {QLatin1String("h"), h}},
                                         w, h, false, &image);
    if (!r.ok || image.isNull()) return {};
#ifdef ZIRAH_READER_SCANIMAGING
    if (const std::optional<double> d = ScanImaging::deskewDegrees(image)) return *d;
#endif
    return {};
}

int PdfDocument::pagesWithoutText()
{
    if (m_status != QLatin1String("ok")) return 0;
    const Reply r = ask(QStringLiteral("textless"), {}, kLong);
    if (!r.ok) return 0;
    Reader answer(r.result);
    const QCborArray pages = answer.array("pages", pageCount());
    if (!answer.ok()) {
        broken(QStringLiteral("textless"));
        return 0;
    }
    return int(pages.size());
}

void PdfDocument::makeSearchable()
{
    if (m_reading >= 0) return;
    generatePendingAppearances();
    const QByteArray before = currentBytes();
    if (before.isEmpty()) { emit readDone(tr("The document couldn't be read.")); return; }
    // The pages with no text, by the reader
    QSet<int> needed;
    {
        const Reply r = ask(QStringLiteral("textless"), {}, kLong);
        Reader answer(r.result);
        for (const QCborValue &v : answer.array("pages", pageCount())) {
            qint64 i;
            if (!Reader::integerOf(v, 0, pageCount() - 1, &i)) { answer.fail(); break; }
            needed.insert(int(i));
        }
        if (!r.ok || !answer.ok()) {
            if (r.ok) broken(QStringLiteral("textless"));
            emit readDone(tr("The document couldn't be read."));
            return;
        }
    }
    m_readCancel = std::make_shared<std::atomic<bool>>(false);
    const auto cancel = m_readCancel;
    const QVector<QSizeF> sizes = m_sizes;
    const std::shared_ptr<DocCore> core = m_core;
    m_reading = 0;
    emit readingChanged();
    QPointer<PdfDocument> self(this);
    struct Out { QByteArray bytes; QString error; int read = 0; };
    auto *watcher = new QFutureWatcher<Out>(this);
    connect(watcher, &QFutureWatcher<Out>::finished, this, [this, watcher, before, cancel] {
        const Out o = watcher->result();
        watcher->deleteLater();
        m_reading = -1;
        emit readingChanged();
        if (cancel->load()) { emit readDone(QString()); return; }
        if (o.bytes.isEmpty()) { emit readDone(o.error.isEmpty() ? tr("No page needed its text read.") : o.error); return; }
        if (!reloadBytes(o.bytes, before)) { emit readDone(tr("The changed document couldn't be read.")); return; }
        Op op;
        op.kind = Op::Snapshot;
        op.label = tr("Make Text Searchable");
        op.bytesBefore = before;
        op.bytesAfter = o.bytes;
        push(op);
        emit readDone(QString());
    });
    watcher->setFuture(QtConcurrent::run([before, needed, sizes, core, cancel, self]() -> Out {
        Out out;
        QTemporaryDir tmp;
        QList<scanocr::Page> pages;
        const int n = int(sizes.size());
        // Pages that already have text get a blank picture, so the text layer's pages line up
        for (int i = 0; i < n; ++i) {
            if (cancel->load()) return out;
            const QSizeF pt = sizes[i];
            const bool needs = needed.contains(i);
            QImage img;
            int dpi = 50;
            if (needs) {
                // The reader draws the page in greys at 300 dpi (less for a huge page)
                const double scale = fittingScale(pt, 300);
                dpi = qMax(1, int(scale * 72 + 0.5));
                const int w = qMax(1, int(pt.width() * scale + 0.5)), h = qMax(1, int(pt.height() * scale + 0.5));
                const Reply r = core->reader.render({{QLatin1String("page"), i}, {QLatin1String("scale"), scale}, {QLatin1String("x"), 0},
                                                     {QLatin1String("y"), 0}, {QLatin1String("w"), w}, {QLatin1String("h"), h},
                                                     {QLatin1String("gray"), true}},
                                                    w, h, true, &img);
                if (!r.ok || img.isNull()) {
                    out.error = r.died ? pdfrender::Client::diedMessage() : tr("Page %1 couldn't be drawn.").arg(i + 1);
                    return out;
                }
                ++out.read;
            } else {
                img = QImage(QSize(qMax(1, qRound(pt.width() / 72 * 50)), qMax(1, qRound(pt.height() / 72 * 50))), QImage::Format_Grayscale8);
                img.fill(Qt::white);
            }
            const QString path = tmp.filePath(QStringLiteral("p%1.png").arg(i));
            img.save(path, "PNG");
            pages << scanocr::Page{path, dpi};
        }
        if (out.read == 0) return out;
        const QByteArray text = scanocr::textLayer(pages, scanocr::readingLanguages(), [self, n](int i) {
            QMetaObject::invokeMethod(self, [self, i, n] { if (self) { self->m_reading = (i + 0.5) / n; emit self->readingChanged(); } }, Qt::QueuedConnection);
        }, cancel.get(), &out.error);
        if (text.isEmpty()) return out;
        const pdfops::Result r = pdfops::withTextLayer(before, text);
        if (!r.ok()) { out.error = r.error; return out; }
        out.bytes = r.bytes;
        return out;
    }));
}

void PdfDocument::cancelReading()
{
    if (m_readCancel) m_readCancel->store(true);
}

QVariantMap PdfDocument::extractPages(const QVariantList &pages, const QString &path)
{
    const QList<int> list = intList(pages);
    if (list.isEmpty()) return fail(tr("Choose pages first."));
    generatePendingAppearances();
    pdfops::Result r = pdfops::extract(currentBytes(), m_password, list);
    if (r.ok()) r = pdfops::addAppearances(r.bytes, QByteArray());
    if (!r.ok()) return fail(r.error);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(r.bytes) != r.bytes.size() || !f.commit())
        return fail(tr("“%1” couldn't be saved: %2").arg(QFileInfo(path).fileName(), f.errorString()));
    return ok();
}

// ---- saving ------------------------------------------------------------------------------------

// Free-text boxes get their drawn appearance when Poppler draws them; the
// reader draws changed pages (tiny) so that appearance is in the file.
void PdfDocument::generatePendingAppearances()
{
    if (m_pendingAppearances.isEmpty()) return;
    QList<int> pages(m_pendingAppearances.cbegin(), m_pendingAppearances.cend());
    ask(QStringLiteral("appearances"), {{QLatin1String("pages"), cborInts(pages)}}, kLong);
    m_pendingAppearances.clear();
}

QString PdfDocument::printCopy()
{
    const QByteArray bytes = currentBytes();
    if (!bytes.startsWith("%PDF-")) return {};
    // Written in place (a fresh name in a folder only this person reads; its walls allow no renames there)
    const QString path = PrintService::newWorkFile();
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return {};
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (f.write(bytes) != bytes.size()) {
        f.remove();
        return {};
    }
    return path;
}

QVariantMap PdfDocument::save(const QString &path)
{
    const QString target = path.isEmpty() ? m_path : QFileInfo(path).absoluteFilePath();
    if (target.isEmpty()) return fail(tr("Choose where to save it."));
    generatePendingAppearances();
    QByteArray bytes = currentBytes();
    if (bytes.isEmpty()) return fail(tr("The document couldn't be written."));
    // Drawn appearances, so other apps show the markup (not for digitally
    // signed files: rewriting them would break the signature).
    if (!m_signed) {
        const pdfops::Result r = pdfops::addAppearances(bytes, m_password);
        if (r.ok()) bytes = r.bytes;
    }
    QSaveFile f(target);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
        return fail(tr("“%1” couldn't be saved: %2").arg(QFileInfo(target).fileName(), f.errorString()));
    m_path = target;
    m_untitled = false;
    m_dirtyNew = false;
    m_cleanDepth = int(m_undo.size());
    emit pathChanged();
    emit modifiedChanged();
    return ok();
}

int PdfDocument::redactionCount()
{
    int n = 0;
    for (int i = 0; i < pageCount(); ++i)
        for (const QVariant &v : annotations(i))
            if (v.toMap().value("type") == "redact") ++n;
    return n;
}

// Each page with redaction boxes becomes a picture of itself with the boxes
// black, drawn and put together by the reader
QByteArray PdfDocument::redactedBytes(QString *error)
{
    const Reply r = ask(QStringLiteral("redact"), {}, kLong, pdfrender::kPdfReply);
    if (!r.ok) {
        if (!error) return {};
        if (r.died) *error = pdfrender::Client::diedMessage();
        else if (r.error == QLatin1String("nothing-marked")) *error = tr("Nothing is marked for redaction.");
        else if (r.error == QLatin1String("page-failed")) *error = tr("Page %1 couldn't be drawn.").arg(r.detail.toInt() + 1);
        else if (r.error == QLatin1String("password")) *error = tr("The password isn't right.");
        else if (r.error == QLatin1String("qpdf")) *error = tr("The PDF couldn't be changed: %1").arg(r.detail);
        else *error = tr("The redacted document couldn't be made.");
        return {};
    }
    Reader answer(r.result);
    const QByteArray bytes = answer.bytes("pdf", pdfrender::kMaxPdfBytes);
    if (!answer.ok() || bytes.isEmpty()) {
        broken(QStringLiteral("redact"));
        if (error) *error = pdfrender::Client::diedMessage();
        return {};
    }
    return bytes;
}

QVariantMap PdfDocument::applyRedactions()
{
    if (redactionCount() == 0) return fail(tr("Nothing is marked for redaction."));
    generatePendingAppearances();
    const QByteArray before = currentBytes();
    QString error;
    const QByteArray after = redactedBytes(&error);
    if (after.isEmpty()) return fail(error);
    if (!reloadBytes(after, before)) return fail(tr("The redacted document couldn't be read."));
    Op op;
    op.kind = Op::Snapshot;
    op.label = tr("Apply Redactions");
    op.bytesBefore = before;
    op.bytesAfter = after;
    push(op);
    return ok();
}

QVariantMap PdfDocument::saveShareable(const QString &path, const QVariantMap &options)
{
    generatePendingAppearances();
    const bool redact = options.value("redact", true).toBool() && redactionCount() > 0;
    QString error;
    const QByteArray bytes = redact ? redactedBytes(&error) : currentBytes();
    if (bytes.isEmpty()) return fail(error.isEmpty() ? tr("The document couldn't be read.") : error);

    pdfops::FinalizeOptions o;
    o.flatten = options.value("flatten", true).toBool();
    o.removeHiddenData = options.value("strip", true).toBool();
    o.newPassword = options.value("password").toString();
    if (options.value("summary").toBool()) {
        QVariantList rows;
        for (const QVariant &v : comments()) {
            const QVariantMap c = v.toMap();
            if (c.value("type") == "redact") continue;
            QString text = c.value("contents").toString();
            if (c.contains("quote") && !c.value("quote").toString().isEmpty())
                text = "“" + c.value("quote").toString() + "”" + (text.isEmpty() ? QString() : "\n" + text);
            rows << QVariantMap{{"page", c.value("page")}, {"kind", c.value("label")}, {"author", c.value("author")},
                                {"date", c.value("date")}, {"text", text}};
        }
        o.appendPdf = pdfops::commentSummary(name(), rows);
    }
    // Marks that weren't applied are only boxes: they don't go into the copy.
    pdfops::Result r = pdfops::finalize(bytes, m_password, o);
    if (!r.ok()) return fail(r.error);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(r.bytes) != r.bytes.size() || !f.commit())
        return fail(tr("“%1” couldn't be saved: %2").arg(QFileInfo(path).fileName(), f.errorString()));
    return ok();
}

// ---- tests ----------------------------------------------------------------------------------------

QString PdfDocument::describeFile(const QString &path)
{
    QFile f(path);
    if (f.size() > pdfrender::kMaxPdfBytes || !f.open(QIODevice::ReadOnly)) return QStringLiteral("not a PDF\n");
    const QByteArray bytes = f.readAll();
    pdfrender::Client reader;
    if (!reader.ensure(bytes.size())) return QStringLiteral("the safe reader couldn't start\n");
    if (!reader.call(QStringLiteral("open"), {{QLatin1String("pdf"), bytes}}).ok) return pdfrender::Client::diedMessage() + "\n";
    const Reply r = reader.call(QStringLiteral("describe"), {}, kLong);
    Reader answer(r.result);
    const QString text = answer.text("text", 4 << 20);
    if (!r.ok || !answer.ok()) return pdfrender::Client::diedMessage() + "\n";
    return pdfrender::cleanText(text, 4 << 20);
}
