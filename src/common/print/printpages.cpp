#include "printpages.h"

#include "client.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QQuickWindow>

#include <atomic>

using pdfrender::Reader;

// What the reader and the worker share, kept alive by whichever ends last
struct PrintPages::Shared
{
    QMutex lock;
    std::unique_ptr<pdfrender::Client> reader;
    QByteArray bytes;          // the document, for a reader that starts again
    QString key;
    std::atomic<int> generation{0};
    QThreadPool pool;
    Shared() { pool.setMaxThreadCount(1); }
};

namespace
{
// Sizes asked of the reader, so a resized sheet reuses pictures
int sizeStep(int want)
{
    for (int s : {96, 192, 384, 768, 1152, 1600})
        if (want <= s) return s;
    return 1600;
}

struct Answer
{
    QString status, problem;
    int pages = 0;
    QImage image;
};

// One "preview" request (a page fitted in a size-pixel box, and the page count),
// with the document sent again if the reader doesn't have it
Answer ask(PrintPages::Shared &s, int page, int size)
{
    Answer out;
    QMutexLocker l(&s.lock);
    if (!s.reader) s.reader = std::make_unique<pdfrender::Client>();
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (!s.reader->alive() && !s.reader->ensure(s.bytes.size())) {
            out.status = QStringLiteral("error");
            out.problem = QCoreApplication::translate("PrintPages", "Zirah’s safe PDF reader didn’t start.");
            return out;
        }
        QCborMap args{{QLatin1String("key"), s.key}, {QLatin1String("page"), page}, {QLatin1String("size"), size}, {QLatin1String("fit"), QLatin1String("box")}};
        if (attempt > 0) args.insert(QLatin1String("pdf"), s.bytes);
        const qint64 maxReply = qint64(size) * size * 4 + 65536;
        const pdfrender::Reply r = s.reader->call(QStringLiteral("preview"), args, pdfrender::kOpenTimeout, maxReply);
        if (r.died && r.error == QLatin1String("gone")) continue;   // it had stopped before: not this document's doing
        if (r.died) {
            out.status = QStringLiteral("error");
            out.problem = pdfrender::Client::diedMessage();
            return out;
        }
        if (!r.ok) {
            if (r.error == QLatin1String("need-bytes")) continue;
            out.status = QStringLiteral("error");
            out.problem = QCoreApplication::translate("PrintPages", "The pages couldn’t be drawn.");
            return out;
        }
        Reader answer(r.result);
        out.status = answer.text("status", 16);
        out.pages = int(answer.integer("pages", 0, 10'000'000));
        if (!answer.ok() || (out.status != QLatin1String("ok") && out.status != QLatin1String("password") && out.status != QLatin1String("error"))) {
            s.reader->kill(QStringLiteral("print preview: an answer that doesn't add up"));
            out.status = QStringLiteral("error");
            out.problem = pdfrender::Client::diedMessage();
            return out;
        }
        if (answer.has("image")) {
            out.image = pdfrender::imageFrom(answer.map().value(QLatin1String("image")), size, size, false);
            if (out.image.isNull()) {
                s.reader->kill(QStringLiteral("print preview: a picture that isn't one"));
                out.status = QStringLiteral("error");
                out.problem = pdfrender::Client::diedMessage();
            }
        }
        if (out.status == QLatin1String("error") && out.problem.isEmpty())
            out.problem = QCoreApplication::translate("PrintPages", "This isn’t a PDF the reader can show.");
        if (out.status == QLatin1String("password"))
            out.problem = QCoreApplication::translate("PrintPages", "This PDF is locked with a password.");
        return out;
    }
    out.status = QStringLiteral("error");
    out.problem = pdfrender::Client::diedMessage();
    return out;
}
}

PrintPages::PrintPages(QObject *parent) : QObject(parent), m_shared(std::make_shared<Shared>()) {}

PrintPages::~PrintPages()
{
    ++m_shared->generation;
    m_shared->pool.clear();
    // The worker holds its own reference; the reader ends when the last one goes
}

void PrintPages::setDocument(const QString &path)
{
    if (path == m_document) {
        // The same file name made again (an app's document after a new paper): look again
        if (!path.isEmpty()) load();
        return;
    }
    m_document = path;
    emit documentChanged();
    load();
}

void PrintPages::load()
{
    const int gen = ++m_shared->generation;
    m_cache.clear();
    m_asked.clear();
    m_count = 0;
    m_problem.clear();
    m_status = m_document.isEmpty() ? QString() : QStringLiteral("loading");
    emit loaded();
    if (m_document.isEmpty()) return;
    const QString path = m_document;
    const QFileInfo fi(path);
    const QString key = fi.absoluteFilePath() + u'|' + QString::number(fi.size()) + u'|' + QString::number(fi.lastModified().toMSecsSinceEpoch()) + u'|'
                        + QString::number(gen);
    std::shared_ptr<Shared> shared = m_shared;
    QPointer<PrintPages> self(this);
    shared->pool.start([shared, self, path, key, gen] {
        if (shared->generation != gen) return;
        Answer a;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.size() > pdfrender::kMaxPdfBytes) {
            a.status = QStringLiteral("error");
            a.problem = QCoreApplication::translate("PrintPages", "The pages couldn’t be read.");
        } else {
            {
                QMutexLocker l(&shared->lock);
                shared->bytes = f.readAll();
                shared->key = key;
            }
            a = ask(*shared, 0, 96);
        }
        QMetaObject::invokeMethod(qApp, [self, a, gen] {
            if (!self || self->m_shared->generation != gen) return;
            self->m_status = a.status;
            self->m_problem = a.problem;
            self->m_count = a.status == QLatin1String("ok") ? a.pages : 0;
            if (!a.image.isNull() && a.image.height() > 0) {
                self->m_aspect = qreal(a.image.width()) / a.image.height();
                self->m_cache.insert(QStringLiteral("0/96"), a.image);
                emit self->aspectChanged();
            }
            emit self->loaded();
            if (!a.image.isNull()) emit self->pageReady(0);
        });
    });
}

QImage PrintPages::page(int index, int size)
{
    if (m_status != QLatin1String("ok") || index < 0 || index >= m_count) return {};
    const int step = sizeStep(size);
    const QString key = QString::number(index) + u'/' + QString::number(step);
    const QImage exact = m_cache.value(key);
    if (!exact.isNull()) return exact;
    if (!m_asked.contains(key)) {
        m_asked.insert(key);
        const int gen = m_shared->generation;
        std::shared_ptr<Shared> shared = m_shared;
        QPointer<PrintPages> self(this);
        shared->pool.start([shared, self, index, step, key, gen] {
            if (shared->generation != gen) return;
            const Answer a = ask(*shared, index, step);
            QMetaObject::invokeMethod(qApp, [self, a, key, index, gen] {
                if (!self || self->m_shared->generation != gen) return;
                if (a.image.isNull()) {
                    if (a.status == QLatin1String("error")) {
                        self->m_status = a.status;
                        self->m_problem = a.problem;
                        emit self->loaded();
                    }
                    return;
                }
                // Keep the sheet's memory small: a few hundred pictures at most
                if (self->m_cache.size() > 400) self->m_cache.clear();
                self->m_cache.insert(key, a.image);
                emit self->pageReady(index);
            });
        });
    }
    // Meanwhile, any size of this page that's here
    QImage best;
    for (auto it = m_cache.cbegin(); it != m_cache.cend(); ++it)
        if (it.key().section(u'/', 0, 0).toInt() == index && it.value().width() > best.width()) best = it.value();
    return best;
}

// ---- one page on the sheet ---------------------------------------------------

PrintPage::PrintPage(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
}

void PrintPage::setPages(PrintPages *p)
{
    if (p == m_pages) return;
    if (m_pages) disconnect(m_pages, nullptr, this, nullptr);
    m_pages = p;
    if (m_pages) {
        connect(m_pages, &PrintPages::pageReady, this, [this](int i) { if (i == m_index) update(); });
        connect(m_pages, &PrintPages::loaded, this, [this] { update(); });
    }
    emit changed();
    update();
}

void PrintPage::setIndex(int i)
{
    if (i == m_index) return;
    m_index = i;
    emit changed();
    update();
}

void PrintPage::setGrey(bool on)
{
    if (on == m_grey) return;
    m_grey = on;
    emit changed();
    update();
}

void PrintPage::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) update();
}

int PrintPage::wantedSize() const
{
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    return qMax(16, int(qMax(width(), height()) * dpr));
}

void PrintPage::paint(QPainter *painter)
{
    QImage img = m_pages && width() > 0 && height() > 0 ? m_pages->page(m_index, wantedSize()) : QImage();
    const bool ready = !img.isNull();
    if (ready != m_ready) {
        m_ready = ready;
        QMetaObject::invokeMethod(this, [this] { emit readyChanged(); }, Qt::QueuedConnection);
    }
    if (!ready) return;
    if (m_grey) img = img.convertToFormat(QImage::Format_Grayscale8);
    const QSizeF s = QSizeF(img.size()).scaled(size(), Qt::KeepAspectRatio);
    const QRectF target((width() - s.width()) / 2, (height() - s.height()) / 2, s.width(), s.height());
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->drawImage(target, img);
}
