#include "scansession.h"

#include "pdfops.h"
#include "scanocr.h"
#ifdef ZIRAH_SCANIMAGING
#include "scanimaging.h"
#endif

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJSEngine>
#include <QLocale>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTransform>
#include <QUrl>
#include <QtConcurrent>

ScanSession::ScanSession(QObject *parent) : QAbstractListModel(parent) {}

ScanSession *ScanSession::create(QQmlEngine *, QJSEngine *)
{
    static ScanSession *one = nullptr;
    if (!one) {
        one = new ScanSession;
        QJSEngine::setObjectOwnership(one, QJSEngine::CppOwnership);
    }
    return one;
}

ScanSession::~ScanSession()
{
    if (m_cancel) m_cancel->store(true);
}

int ScanSession::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_pages.size()); }

QVariant ScanSession::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_pages.size()) return {};
    const Page &p = m_pages.at(index.row());
    switch (role) {
    case IdRole: return p.id;
    case UrlRole: return QUrl::fromLocalFile(p.thumb).toString();
    case SourceRole: return p.source;
    case WidthRole: return p.width;
    case HeightRole: return p.height;
    case DpiRole: return p.dpi;
    case NumberRole: return index.row() + 1;
    }
    return {};
}

QHash<int, QByteArray> ScanSession::roleNames() const
{
    return {{IdRole, "pageId"}, {UrlRole, "url"}, {SourceRole, "source"}, {WidthRole, "pictureWidth"},
            {HeightRole, "pictureHeight"}, {DpiRole, "dpi"}, {NumberRole, "number"}};
}

void ScanSession::setSearchable(bool on)
{
    if (on == m_searchable) return;
    m_searchable = on;
    emit settingsChanged();
}

bool ScanSession::canRead() const { return scanocr::hasLanguage(QStringLiteral("eng")); }

bool ScanSession::ensureDir()
{
    if (m_dir && m_dir->isValid()) return true;
    // On disk, not in memory: pages at 600 dpi are big
    const QString parent = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah");
    QDir().mkpath(parent);
    m_dir = std::make_unique<QTemporaryDir>(parent + QStringLiteral("/scan-pages-XXXXXX"));
    return m_dir->isValid();
}

// The picture (lossless, so a page isn't compressed twice) and a small picture for the lists
bool ScanSession::store(Page &page, const QImage &image)
{
    if (!ensureDir() || image.isNull()) return false;
    ++page.rev;
    if (!page.picture.isEmpty()) QFile::remove(page.picture);
    if (!page.thumb.isEmpty()) QFile::remove(page.thumb);
    page.picture = m_dir->filePath(QStringLiteral("page-%1-%2.png").arg(page.id).arg(page.rev));
    page.thumb = m_dir->filePath(QStringLiteral("thumb-%1-%2.png").arg(page.id).arg(page.rev));
    QImage stored = image;
    stored.setDotsPerMeterX(qRound(page.dpi / 0.0254));
    stored.setDotsPerMeterY(qRound(page.dpi / 0.0254));
    if (!stored.save(page.picture, "PNG")) return false;
    image.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(page.thumb, "PNG");
    page.width = image.width();
    page.height = image.height();
    return true;
}

int ScanSession::addPicture(const QImage &image, int dpi, const QString &source, int at)
{
    Page p;
    p.id = m_nextId++;
    p.dpi = dpi > 0 ? dpi : 300;
    p.source = source;
    if (!store(p, image)) return -1;
    const int row = at < 0 || at > m_pages.size() ? int(m_pages.size()) : at;
    beginInsertRows({}, row, row);
    m_pages.insert(row, p);
    endInsertRows();
    if (row + 1 < m_pages.size()) emit dataChanged(index(row + 1), index(int(m_pages.size()) - 1), {NumberRole});
    emit countChanged();
    return row;
}

void ScanSession::replacePicture(int row, const QImage &image, int dpi, const QString &source)
{
    if (row < 0 || row >= m_pages.size()) return;
    Page &p = m_pages[row];
    p.dpi = dpi > 0 ? dpi : p.dpi;
    p.source = source;
    if (store(p, image)) emit dataChanged(index(row), index(row));
}

void ScanSession::remove(int row)
{
    if (row < 0 || row >= m_pages.size()) return;
    beginRemoveRows({}, row, row);
    const Page p = m_pages.takeAt(row);
    endRemoveRows();
    QFile::remove(p.picture);
    QFile::remove(p.thumb);
    if (!p.photo.isEmpty()) QFile::remove(p.photo);
    if (row < m_pages.size()) emit dataChanged(index(row), index(int(m_pages.size()) - 1), {NumberRole});
    emit countChanged();
}

void ScanSession::move(int from, int to)
{
    if (from < 0 || from >= m_pages.size() || to < 0 || to > m_pages.size() || to == from || to == from + 1) return;
    beginMoveRows({}, from, from, {}, to);
    m_pages.move(from, to > from ? to - 1 : to);
    endMoveRows();
    emit dataChanged(index(0), index(int(m_pages.size()) - 1), {NumberRole});
}

void ScanSession::turn(int row, int degrees)
{
    if (row < 0 || row >= m_pages.size() || degrees % 90 != 0) return;
    Page &p = m_pages[row];
    const QImage img(p.picture);
    if (img.isNull()) return;
    if (store(p, img.transformed(QTransform().rotate(degrees)))) emit dataChanged(index(row), index(row));
}

void ScanSession::clear()
{
    if (m_pages.isEmpty()) return;
    beginResetModel();
    for (const Page &p : std::as_const(m_pages)) {
        QFile::remove(p.picture);
        QFile::remove(p.thumb);
    }
    m_pages.clear();
    endResetModel();
    emit countChanged();
}

QString ScanSession::pictureUrl(int row) const
{
    return row >= 0 && row < m_pages.size() ? QUrl::fromLocalFile(m_pages.at(row).picture).toString() : QString();
}

void ScanSession::addDemoPages(int n)
{
    const QStringList titles{QStringLiteral("Tenancy agreement"), QStringLiteral("Repairs"), QStringLiteral("Inventory"), QStringLiteral("Notice"),
                             QStringLiteral("Receipt"), QStringLiteral("Meter readings")};
    for (int i = 0; i < n; ++i) {
        QImage img(620, 877, QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        QFont f(QStringLiteral("DejaVu Sans"));
        f.setPixelSize(30);
        f.setBold(true);
        p.setFont(f);
        p.setPen(QColor("#1E293B"));
        p.drawText(56, 110, titles.at(i % titles.size()));
        for (int l = 0; l < 22; ++l) p.fillRect(56, 160 + l * 28, l % 5 == 4 ? 300 : 500, 8, QColor("#C5CCD6"));
        p.end();
        addPicture(img, 75, i % 3 == 1 ? QStringLiteral("feeder") : QStringLiteral("glass"));
    }
}

QString ScanSession::thumbUrl(int row) const
{
    return row >= 0 && row < m_pages.size() ? QUrl::fromLocalFile(m_pages.at(row).thumb).toString() : QString();
}

QStringList ScanSession::picturePaths() const
{
    QStringList out;
    for (const Page &p : m_pages) out << p.picture;
    return out;
}

QList<int> ScanSession::pictureDpis() const
{
    QList<int> out;
    for (const Page &p : m_pages) out << p.dpi;
    return out;
}

void ScanSession::setBusy(const QString &busy, double progress, const QString &text)
{
    m_busy = busy;
    m_progress = progress;
    m_progressText = text;
    emit busyChanged();
}

void ScanSession::make()
{
    if (!m_busy.isEmpty() || m_pages.isEmpty() || !ensureDir()) return;
    QList<pdfops::ScanPicture> pictures;
    QList<scanocr::Page> pages;
    for (const Page &p : std::as_const(m_pages)) {
        pictures << pdfops::ScanPicture{p.picture, p.dpi};
        pages << scanocr::Page{p.picture, p.dpi};
    }
    const bool read = m_searchable && canRead();
    const QString out = m_dir->filePath(QStringLiteral("made-%1.pdf").arg(++m_made));
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    const auto cancel = m_cancel;
    const int n = int(pages.size());
    setBusy(QStringLiteral("making"), 0, tr("Making the PDF…"));
    QPointer<ScanSession> self(this);
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, out, cancel] {
        const QString error = watcher->result();
        watcher->deleteLater();
        setBusy(QString(), 0, QString());
        if (cancel->load()) return;
        emit made(error.isEmpty() ? out : QString(), error);
    });
    watcher->setFuture(QtConcurrent::run([pictures, pages, read, out, cancel, n, self]() -> QString {
        QString error;
        QByteArray pdf = pdfops::fromScans(pictures, &error);
        if (pdf.isEmpty()) return error;
        if (read) {
            const QByteArray text = scanocr::textLayer(pages, scanocr::readingLanguages(), [self, n](int i) {
                QMetaObject::invokeMethod(self, [self, i, n] {
                    if (self) self->setBusy(QStringLiteral("reading"), (i + 0.5) / n, tr("Reading the text on page %1 of %2…").arg(i + 1).arg(n));
                }, Qt::QueuedConnection);
            }, cancel.get(), &error);
            if (cancel->load()) return QString();
            // Text that couldn't be read leaves the pages as they are, not the scan undone
            if (!text.isEmpty()) {
                const pdfops::Result r = pdfops::withTextLayer(pdf, text);
                if (r.ok()) pdf = r.bytes;
            }
        }
        QSaveFile f(out);
        if (!f.open(QIODevice::WriteOnly) || f.write(pdf) != pdf.size() || !f.commit()) return tr("The PDF couldn't be written.");
        return QString();
    }));
}

void ScanSession::cancelMaking()
{
    if (m_cancel) m_cancel->store(true);
}

QString ScanSession::suggestedPath() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString stamp = tr("Scan %1").arg(QLocale().toString(QDateTime::currentDateTime(), QStringLiteral("d MMM yyyy HH.mm")));
    for (int n = 1;; ++n) {
        const QString path = dir + u'/' + (n == 1 ? stamp : QStringLiteral("%1 (%2)").arg(stamp).arg(n)) + QStringLiteral(".pdf");
        if (!QFileInfo::exists(path)) return path;
    }
}

QString ScanSession::saveCopy(const QString &madePath, const QString &path) const
{
    QDir().mkpath(QFileInfo(path).path());
    QFile in(madePath);
    QSaveFile f(path);
    if (!in.open(QIODevice::ReadOnly) || !f.open(QIODevice::WriteOnly)) return tr("“%1” couldn't be saved.").arg(QFileInfo(path).fileName());
    const QByteArray bytes = in.readAll();
    if (f.write(bytes) != bytes.size() || !f.commit()) return tr("“%1” couldn't be saved: %2").arg(QFileInfo(path).fileName(), f.errorString());
    return QString();
}

qint64 ScanSession::fileSize(const QString &path) const { return QFileInfo(path).size(); }

void ScanSession::savePictures(const QString &folder, const QString &name, const QString &type)
{
    if (!m_busy.isEmpty() || m_pages.isEmpty()) return;
    const bool jpeg = type == QLatin1String("jpeg");
    // A folder of its own, named as the person said; "(2)" when that's taken
    QString clean = name.trimmed();
    clean.replace(u'/', u' ');
    if (clean.isEmpty() || clean == QLatin1String(".") || clean == QLatin1String("..")) clean = QFileInfo(suggestedPath()).completeBaseName();
    QString target = QDir(folder).filePath(clean);
    for (int n = 2; QFileInfo::exists(target) && n < 1000; ++n) target = QDir(folder).filePath(QStringLiteral("%1 (%2)").arg(clean).arg(n));
    struct Job { QString picture; int dpi; };
    QList<Job> jobs;
    for (const Page &p : std::as_const(m_pages)) jobs << Job{p.picture, p.dpi};
    const int n = int(jobs.size());
    const int width = QString::number(n).size();   // "Page 01" when there are ten or more, so they sort
    setBusy(QStringLiteral("saving"), 0, tr("Saving the pictures…"));
    auto *watcher = new QFutureWatcher<QPair<QStringList, QString>>(this);
    connect(watcher, &QFutureWatcher<QPair<QStringList, QString>>::finished, this, [this, watcher, target] {
        const QPair<QStringList, QString> r = watcher->result();
        watcher->deleteLater();
        setBusy(QString(), 0, QString());
        emit picturesSaved(r.second.isEmpty() ? target : QString(), r.first, r.second);
    });
    QPointer<ScanSession> self(this);
    watcher->setFuture(QtConcurrent::run([jobs, target, jpeg, width, n, self]() -> QPair<QStringList, QString> {
        QStringList files;
        if (!QDir().mkpath(target)) return {files, tr("The folder “%1” couldn't be made.").arg(QFileInfo(target).fileName())};
        for (int i = 0; i < jobs.size(); ++i) {
            QImage img(jobs[i].picture);
            if (img.isNull()) return {files, tr("Page %1 couldn't be read again.").arg(i + 1)};
            img.setDotsPerMeterX(qRound(jobs[i].dpi / 0.0254));
            img.setDotsPerMeterY(qRound(jobs[i].dpi / 0.0254));
            const QString file = QDir(target).filePath(tr("Page %1").arg(i + 1, width, 10, QChar(u'0')) + (jpeg ? QStringLiteral(".jpg") : QStringLiteral(".png")));
            QSaveFile f(file);
            if (!f.open(QIODevice::WriteOnly) || !img.save(&f, jpeg ? "JPEG" : "PNG", jpeg ? 90 : -1) || !f.commit())
                return {files, tr("“%1” couldn't be saved.").arg(QFileInfo(file).fileName())};
            files << file;
            QMetaObject::invokeMethod(self, [self, i, n] {
                if (self) self->setBusy(QStringLiteral("saving"), (i + 1.0) / n, tr("Saving picture %1 of %2…").arg(i + 1).arg(n));
            }, Qt::QueuedConnection);
        }
        return {files, QString()};
    }));
}

// ================= Pages from a phone =================

QImage ScanSession::pageFromPhoto(const QImage &photo, QPolygonF *corners, const QString &look, int *dpi, bool *found)
{
    if (photo.isNull()) return {};
#ifdef ZIRAH_SCANIMAGING
    if (corners->size() != 4) {
        const std::optional<QPolygonF> c = ScanImaging::findPageCorners(photo);
        *found = c.has_value();
        *corners = c ? *c : QPolygonF({QPointF(0, 0), QPointF(photo.width(), 0), QPointF(photo.width(), photo.height()), QPointF(0, photo.height())});
    }
    const QSizeF size = ScanImaging::pageSizeFor(*corners, photo.size());
    QImage page = ScanImaging::flattened(photo, *corners, size.toSize());
    page = ScanImaging::unbent(page);
    const ScanImaging::Look l = look == QLatin1String("grey") ? ScanImaging::Look::Grey : look == QLatin1String("bw") ? ScanImaging::Look::BlackAndWhite
                              : look == QLatin1String("photo") ? ScanImaging::Look::Photo : ScanImaging::Look::Colour;
    page = ScanImaging::withLook(page, l);
    // The paper's real width: A4/A5 and Letter when the proportions say so, else A4's
    const double ratio = size.height() / qMax(1.0, size.width());
    const double mm = qAbs(ratio - 11.0 / 8.5) < 0.03 ? 215.9 : 210.0;
    *dpi = qMax(72, qRound(page.width() / (mm / 25.4)));
    return page;
#else
    *found = false;
    *dpi = qMax(72, qRound(photo.width() / (210 / 25.4)));
    Q_UNUSED(corners) Q_UNUSED(look)
    return photo;
#endif
}

void ScanSession::addPhonePhoto(const QString &path, int n, int replaces)
{
    if (!ensureDir()) return;
    // The photo comes into the scan's own folder; the helper's copy goes
    const QString photoPath = m_dir->filePath(QStringLiteral("photo-%1.jpg").arg(m_nextId + 1000 + n));
    QFile::remove(photoPath);
    if (!QFile::rename(path, photoPath) && !QFile::copy(path, photoPath)) return;
    QFile::remove(path);
    ++m_working;
    emit workingChanged();
    struct Made { QImage page; QPolygonF corners; int dpi = 300; bool found = false; };
    auto *watcher = new QFutureWatcher<Made>(this);
    connect(watcher, &QFutureWatcher<Made>::finished, this, [this, watcher, photoPath, n, replaces] {
        const Made m = watcher->result();
        watcher->deleteLater();
        --m_working;
        emit workingChanged();
        if (m.page.isNull()) return;
        int row = -1;
        for (int i = 0; replaces > 0 && i < m_pages.size(); ++i)
            if (m_pages[i].phoneN == replaces) row = i;
        if (row >= 0) {
            Page &p = m_pages[row];
            QFile::remove(p.photo);
            p.photo = photoPath;
            p.corners = m.corners;
            p.found = m.found;
            p.phoneN = n;
            p.dpi = m.dpi;
            if (store(p, m.page)) emit dataChanged(index(row), index(row));
        } else {
            row = addPicture(m.page, m.dpi, QStringLiteral("phone"));
            if (row < 0) return;
            Page &p = m_pages[row];
            p.photo = photoPath;
            p.corners = m.corners;
            p.found = m.found;
            p.look = QStringLiteral("colour");
            p.phoneN = n;
        }
        emit phonePageAdded(row);
    });
    watcher->setFuture(QtConcurrent::run([photoPath]() {
        Made m;
        QImageReader reader(photoPath);
        reader.setAutoTransform(true);   // a phone's photo says which way up it was taken
        const QImage photo = reader.read();
        m.page = pageFromPhoto(photo, &m.corners, QStringLiteral("colour"), &m.dpi, &m.found);
        return m;
    }));
}

QVariantMap ScanSession::phoneInfo(int row) const
{
    if (row < 0 || row >= m_pages.size() || m_pages.at(row).photo.isEmpty()) return {};
    const Page &p = m_pages.at(row);
    QImageReader reader(p.photo);
    reader.setAutoTransform(true);
    const QSize size = reader.size().isValid() ? reader.size() : QSize(1, 1);
    // QImageReader's size is before turning; a quarter turn swaps the sides
    const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
    const QSizeF s = turned ? QSizeF(size.height(), size.width()) : QSizeF(size);
    QVariantList corners;
    for (const QPointF &c : p.corners) corners << QVariantMap{{"x", c.x() / s.width()}, {"y", c.y() / s.height()}};
    return {{"photo", QUrl::fromLocalFile(p.photo).toString()}, {"w", s.width()}, {"h", s.height()}, {"corners", corners},
            {"look", p.look}, {"n", p.phoneN}, {"found", p.found}};
}

void ScanSession::remake(int row)
{
    if (row < 0 || row >= m_pages.size() || m_pages.at(row).photo.isEmpty()) return;
    const Page p = m_pages.at(row);
    ++m_working;
    emit workingChanged();
    const int id = p.id;
    struct Made { QImage page; int dpi = 300; };
    auto *watcher = new QFutureWatcher<Made>(this);
    connect(watcher, &QFutureWatcher<Made>::finished, this, [this, watcher, id] {
        const Made m = watcher->result();
        watcher->deleteLater();
        --m_working;
        emit workingChanged();
        for (int i = 0; i < m_pages.size(); ++i) {
            if (m_pages[i].id != id || m.page.isNull()) continue;
            m_pages[i].dpi = m.dpi;
            if (store(m_pages[i], m.page)) emit dataChanged(index(i), index(i));
        }
    });
    const QString photoPath = p.photo, look = p.look;
    const QPolygonF corners = p.corners;
    watcher->setFuture(QtConcurrent::run([photoPath, look, corners]() {
        Made m;
        QImageReader reader(photoPath);
        reader.setAutoTransform(true);
        QPolygonF c = corners;
        bool found = true;
        m.page = pageFromPhoto(reader.read(), &c, look, &m.dpi, &found);
        return m;
    }));
}

void ScanSession::setCorners(int row, const QVariantList &corners)
{
    if (row < 0 || row >= m_pages.size() || corners.size() != 4) return;
    const QVariantMap info = phoneInfo(row);
    if (info.isEmpty()) return;
    QPolygonF c;
    for (const QVariant &v : corners) c << QPointF(v.toMap().value("x").toDouble() * info.value("w").toDouble(), v.toMap().value("y").toDouble() * info.value("h").toDouble());
    m_pages[row].corners = c;
    remake(row);
}

void ScanSession::setLook(int row, const QString &look)
{
    if (row < 0 || row >= m_pages.size() || m_pages.at(row).look == look) return;
    m_pages[row].look = look;
    remake(row);
}
