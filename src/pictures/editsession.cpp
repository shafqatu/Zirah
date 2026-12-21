#include "editsession.h"

#include "drawdocument.h"
#include "images.h"
#include "loader.h"
#include "lossless.h"
#include "meta.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QStandardPaths>
#include <QtConcurrent>

namespace Pictures
{
namespace
{
const int kPreviewSide = 1600;
EditSession *g_current = nullptr;

QString originalsDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/pictures/originals";
}

QString sizeText(qint64 b) { return QLocale().formattedDataSize(b, 1, QLocale::DataSizeTraditionalFormat); }

SaveOptions optionsFrom(const QVariantMap &m, const QString &originalPath)
{
    SaveOptions o;
    o.kind = m.value("kind", "jpeg").toString();
    o.quality = qBound(1, m.value("quality", 85).toInt(), 100);
    o.keepDetails = m.value("keepDetails", true).toBool();
    o.keepLocation = m.value("keepLocation", false).toBool();
    o.sRGB = m.value("sRGB", true).toBool();
    o.originalPath = originalPath;
    return o;
}

// The part of the picture shown in Export's 100% peek: the most detailed 256 × 160
QRect peekRect(const QImage &img)
{
    const QSize s(256, 160);
    if (img.width() <= s.width() || img.height() <= s.height()) return img.rect();
    // A little search on a coarse grid for the busiest place (detail shows compression best)
    const QImage g = img.scaled(img.width() / 8, img.height() / 8, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_Grayscale8);
    QPoint best(img.width() / 2, img.height() / 2);
    double bestScore = -1;
    const int cw = s.width() / 8, ch = s.height() / 8;
    for (int y = 0; y + ch < g.height(); y += qMax(1, ch / 2))
        for (int x = 0; x + cw < g.width(); x += qMax(1, cw / 2)) {
            double sum = 0;
            for (int yy = y; yy < y + ch; ++yy) {
                const uchar *r = g.constScanLine(yy);
                for (int xx = x + 1; xx < x + cw; ++xx) sum += std::abs(int(r[xx]) - int(r[xx - 1]));
            }
            if (sum > bestScore) { bestScore = sum; best = QPoint((x + cw / 2) * 8, (y + ch / 2) * 8); }
        }
    QRect r(QPoint(0, 0), s);
    r.moveCenter(best);
    return r.intersected(img.rect()).isValid() ? r.translated(qMax(0, -r.left()) - qMax(0, r.right() - img.width() + 1),
                                                             qMax(0, -r.top()) - qMax(0, r.bottom() - img.height() + 1))
                                               : img.rect();
}
}

EditSession *EditSession::current() { return g_current; }

EditSession::EditSession(QObject *parent) : QObject(parent), m_doc(new DrawDocument(this))
{
    g_current = this;
    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(16);
    connect(&m_previewTimer, &QTimer::timeout, this, &EditSession::renderPreview);
    m_batch = QVariantMap{{"running", false}, {"done", 0}, {"total", 0}};
    QTimer::singleShot(5000, this, &EditSession::pruneBackups);
}

EditSession::~EditSession()
{
    m_batchStop = true;
    if (g_current == this) g_current = nullptr;
}

QObject *EditSession::markup() const { return m_doc; }

bool EditSession::modified() const
{
    return !m_recipe.isIdentity() || (m_doc && m_doc->count() > 0);
}

QSize EditSession::croppedSize() const
{
    return m_original.isNull() ? QSize() : geometrySize(m_original.size(), m_recipe);
}

QSize EditSession::resultSize() const
{
    return m_recipe.resize.isValid() && !m_recipe.resize.isEmpty() ? m_recipe.resize : croppedSize();
}

void EditSession::setTool(const QString &t)
{
    if (t == m_tool) return;
    m_tool = t;
    emit toolChanged();
    schedulePreview();
    if (t == QLatin1String("Mark up")) prepareMarkup();
}

// ---- the session -----------------------------------------------------------------------------

void EditSession::start(const QString &path)
{
    if (path.isEmpty()) return;
    m_path = path;
    m_active = true;
    m_error.clear();
    m_recipe = Recipe();
    m_undo.clear();
    m_redo.clear();
    m_tool = QStringLiteral("Adjust");
    m_doc->clear();
    m_markupReady = false;
    m_preview = QImage();
    emit toolChanged();
    emit activeChanged();
    emit recipeChanged();
    emit backupChanged();
    loadOriginal(path);
}

void EditSession::startWith(const QImage &picture, const QString &path, const QVariantMap &recipe)
{
    m_path = path;
    m_active = true;
    m_original = picture;
    m_base = picture.width() > kPreviewSide || picture.height() > kPreviewSide
                 ? picture.scaled(kPreviewSide, kPreviewSide, Qt::KeepAspectRatio, Qt::SmoothTransformation) : picture;
    m_recipe = Recipe::fromMap(recipe);
    LookProvider::setSource(m_base.scaled(320, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    ++m_lookRev;
    emit lookRevChanged();
    emit activeChanged();
    emit recipeChanged();
    renderPreview();
}

void EditSession::loadOriginal(const QString &path)
{
    m_loading = true;
    emit stateChanged();
    const quint64 ticket = ++m_loadTicket;
    auto *w = new QFutureWatcher<QPair<QImage, QString>>(this);
    connect(w, &QFutureWatcher<QPair<QImage, QString>>::finished, this, [this, w, ticket] {
        const auto [img, err] = w->result();
        w->deleteLater();
        if (ticket != m_loadTicket) return;
        m_loading = false;
        if (img.isNull()) {
            m_error = err.isEmpty() ? tr("This picture couldn't be read for editing.") : err;
            emit stateChanged();
            return;
        }
        m_original = img.convertToFormat(img.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
        m_base = m_original.width() > kPreviewSide || m_original.height() > kPreviewSide
                     ? m_original.scaled(kPreviewSide, kPreviewSide, Qt::KeepAspectRatio, Qt::SmoothTransformation) : m_original;
        LookProvider::setSource(m_base.scaled(320, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        ++m_lookRev;
        emit lookRevChanged();
        emit activeChanged();
        emit stateChanged();
        emit recipeChanged();
        renderPreview();
    });
    w->setFuture(QtConcurrent::run([path] {
        QString err;
        // SVG is drawn at a good size for editing; everything else read in full
        if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive)) {
            const Loaded l = load(path, 0, 3000);
            return qMakePair(l.frames.isEmpty() ? QImage() : l.frames.first().image, l.error);
        }
        if (isRaw(path)) {
            const Loaded l = load(path, 0, -1);           // developed in full
            return qMakePair(l.frames.isEmpty() ? QImage() : l.frames.first().image, l.error);
        }
        QImage img = readPicture(path, &err);
        return qMakePair(img, err);
    }));
}

void EditSession::cancel()
{
    ++m_loadTicket;
    ++m_previewTicket;
    m_active = false;
    m_original = QImage();
    m_base = QImage();
    m_preview = QImage();
    m_before = QImage();
    m_doc->clear();
    m_markupReady = false;
    emit activeChanged();
    emit previewChanged();
    emit finished();
}

void EditSession::done()
{
    if (!modified()) {
        cancel();
        return;
    }
    QVariantMap o{{"kind", replaceKind()}, {"quality", 92}, {"keepDetails", true}, {"keepLocation", true}, {"sRGB", false}};
    if (canReplace()) replaceOriginal(o);
    else {
        // Raw, layered and drawn pictures can't be written as themselves: a JPEG beside them
        o["kind"] = QStringLiteral("jpeg");
        o["name"] = copyName(QStringLiteral("jpeg"));
        saveCopy(o);
    }
}

bool EditSession::canReplace() const
{
    if (m_path.isEmpty() || !QFileInfo(m_path).isWritable()) return false;
    const QString kind = kindForSuffix(QFileInfo(m_path).suffix());
    const SaveKind *k = kind.isEmpty() ? nullptr : saveKind(kind);
    return k && k->available;
}

QString EditSession::replaceKind() const
{
    const QString kind = kindForSuffix(QFileInfo(m_path).suffix());
    return kind.isEmpty() ? QStringLiteral("jpeg") : kind;
}

QString EditSession::copyName(const QString &kind) const
{
    Q_UNUSED(kind);
    const QFileInfo fi(m_path);
    return tr("%1 (edited)").arg(fi.completeBaseName());
}

// ---- changes ---------------------------------------------------------------------------------

void EditSession::changeRecipe(const Recipe &r, const QString &mergeKey)
{
    // A slider dragged is one undo step; a pause or another control starts a new one
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (mergeKey.isEmpty() || mergeKey != m_mergeKey || now - m_mergeAt > 1500) {
        m_undo.append(m_recipe);
        if (m_undo.size() > 100) m_undo.removeFirst();
    }
    m_redo.clear();
    m_mergeKey = mergeKey;
    m_mergeAt = now;
    m_recipe = r;
    emit recipeChanged();
    schedulePreview();
}

void EditSession::commit()
{
    m_mergeKey.clear();
}

void EditSession::set(const QString &key, const QVariant &value)
{
    QVariantMap m = m_recipe.toMap();
    if (m.value(key) == value) return;
    m.insert(key, value);
    changeRecipe(Recipe::fromMap(m), key);
}

void EditSession::setMany(const QVariantMap &values)
{
    QVariantMap m = m_recipe.toMap();
    for (auto it = values.begin(); it != values.end(); ++it) m.insert(it.key(), it.value());
    changeRecipe(Recipe::fromMap(m), QString());
}

void EditSession::reset(const QString &key)
{
    QVariantMap m = m_recipe.toMap();
    const QVariantMap plain = Recipe().toMap();
    if (!plain.contains(key)) return;
    m.insert(key, plain.value(key));
    changeRecipe(Recipe::fromMap(m), QString());
}

void EditSession::resetAll()
{
    if (m_recipe.isIdentity()) return;
    changeRecipe(Recipe(), QString());
}

void EditSession::autoEnhance(int amount)
{
    if (m_base.isNull()) return;
    const Recipe a = Pictures::autoEnhance(m_base, amount);
    Recipe r = m_recipe;
    // Only the light and colour; the crop and the rest stay
    r.exposure = a.exposure; r.contrast = a.contrast; r.highlights = a.highlights; r.shadows = a.shadows;
    r.whites = a.whites; r.blacks = a.blacks; r.warmth = a.warmth; r.tint = a.tint; r.vibrance = a.vibrance;
    r.saturation = a.saturation; r.curve = a.curve; r.curveR = a.curveR; r.curveG = a.curveG; r.curveB = a.curveB;
    changeRecipe(r, QString());
}

void EditSession::pickGrey(qreal fx, qreal fy)
{
    if (m_preview.isNull()) return;
    int warmth = 0, tint = 0;
    // The preview already has the current balance: add to it
    greyPoint(m_preview, QPointF(fx, fy), warmth, tint);
    Recipe r = m_recipe;
    r.warmth = qBound(-100, r.warmth + warmth, 100);
    r.tint = qBound(-100, r.tint + tint, 100);
    changeRecipe(r, QString());
}

void EditSession::levelHorizon()
{
    if (m_base.isNull()) return;
    // Measured on the picture as turned (not yet straightened)
    Recipe g;
    g.quarterTurns = m_recipe.quarterTurns;
    g.flipH = m_recipe.flipH;
    g.flipV = m_recipe.flipV;
    const QImage turned = applyGeometry(m_base, g);
    Recipe r = m_recipe;
    r.straighten = qBound<qreal>(-45, levelAngle(turned), 45);
    changeRecipe(r, QString());
}

void EditSession::setLook(const QString &id)
{
    Recipe r = m_recipe;
    r.look = id == QLatin1String("original") ? QString() : id;
    if (r.look.isEmpty()) r.lookStrength = 100;
    changeRecipe(r, QString());
}

void EditSession::turn(int quarterTurns)
{
    Recipe r = m_recipe;
    r.quarterTurns = ((r.quarterTurns + quarterTurns) % 4 + 4) % 4;
    r.crop = QRectF();                     // a crop of the old way round doesn't fit
    changeRecipe(r, QString());
}

void EditSession::flip(bool horizontal)
{
    Recipe r = m_recipe;
    if (horizontal) r.flipH = !r.flipH;
    else r.flipV = !r.flipV;
    if (!r.crop.isNull()) r.crop = horizontal ? QRectF(1 - r.crop.right(), r.crop.y(), r.crop.width(), r.crop.height())
                                             : QRectF(r.crop.x(), 1 - r.crop.bottom(), r.crop.width(), r.crop.height());
    changeRecipe(r, QString());
}

void EditSession::setCrop(qreal x, qreal y, qreal w, qreal h)
{
    Recipe r = m_recipe;
    QRectF c(qBound<qreal>(0, x, 1), qBound<qreal>(0, y, 1), w, h);
    c = c.intersected(QRectF(0, 0, 1, 1));
    if (c.width() > 0.999 && c.height() > 0.999) c = QRectF();
    if (c == r.crop) return;
    r.crop = c;
    changeRecipe(r, QStringLiteral("crop"));
}

void EditSession::setAspect(const QString &aspect)
{
    // The biggest box of that shape in the middle of the turned, straightened picture
    Recipe noCrop = m_recipe;
    noCrop.crop = QRectF();
    const QSize full = geometrySize(m_original.size(), noCrop);
    if (full.isEmpty()) return;
    qreal ratio = 0;
    if (aspect == QLatin1String("original")) ratio = qreal(m_original.width()) / m_original.height();
    else if (aspect == QLatin1String("square")) ratio = 1;
    else if (aspect.contains(':')) ratio = aspect.section(':', 0, 0).toDouble() / qMax(0.01, aspect.section(':', 1, 1).toDouble());
    if (ratio <= 0) { setCrop(0, 0, 1, 1); return; }
    // Turned pictures: "4:5" stays upright, as people mean it
    qreal w = 1, h = (full.width() / ratio) / full.height();
    if (h > 1) { h = 1; w = (full.height() * ratio) / full.width(); }
    setCrop((1 - w) / 2, (1 - h) / 2, w, h);
}

void EditSession::addSpot(const QVariantMap &spot)
{
    Recipe r = m_recipe;
    r.spots.append(Spot::fromMap(spot));
    changeRecipe(r, QString());
}

void EditSession::setResizeLongest(int px)
{
    Recipe r = m_recipe;
    const QSize s = croppedSize();
    if (px <= 0 || s.isEmpty()) r.resize = QSize();
    else r.resize = s.scaled(px, px, Qt::KeepAspectRatio);
    changeRecipe(r, QStringLiteral("resize"));
}

void EditSession::setResize(int w, int h)
{
    Recipe r = m_recipe;
    r.resize = w > 0 && h > 0 ? QSize(w, h) : QSize();
    if (r.resize == croppedSize()) r.resize = QSize();
    changeRecipe(r, QStringLiteral("resize"));
}

void EditSession::undo()
{
    if (m_undo.isEmpty()) return;
    m_redo.append(m_recipe);
    m_recipe = m_undo.takeLast();
    m_mergeKey.clear();
    emit recipeChanged();
    schedulePreview();
}

void EditSession::redo()
{
    if (m_redo.isEmpty()) return;
    m_undo.append(m_recipe);
    m_recipe = m_redo.takeLast();
    m_mergeKey.clear();
    emit recipeChanged();
    schedulePreview();
}

// ---- the preview -----------------------------------------------------------------------------

Recipe EditSession::recipeForTool() const
{
    Recipe r = m_recipe;
    if (m_tool == QLatin1String("Retouch")) {
        // On the original's pixels: no turn, straighten or crop
        r.quarterTurns = 0; r.flipH = r.flipV = false; r.straighten = 0; r.leanH = r.leanV = 0; r.crop = QRectF();
    } else if (m_tool == QLatin1String("Crop")) {
        r.crop = QRectF();                 // the frame is drawn over it
    }
    r.resize = QSize();                    // the preview is small anyway
    return r;
}

void EditSession::schedulePreview()
{
    if (!m_active || m_base.isNull()) return;
    if (m_previewRunning) { m_previewAgain = true; return; }
    m_previewTimer.start();
}

void EditSession::renderPreview()
{
    if (m_base.isNull()) return;
    m_previewRunning = true;
    m_previewAgain = false;
    const quint64 ticket = ++m_previewTicket;
    const QImage base = m_base;
    const Recipe r = recipeForTool();
    struct Out { QImage img, before; QVariantList hist; };
    auto *w = new QFutureWatcher<Out>(this);
    connect(w, &QFutureWatcher<Out>::finished, this, [this, w, ticket] {
        const Out o = w->result();
        w->deleteLater();
        m_previewRunning = false;
        if (ticket == m_previewTicket) {
            m_preview = o.img;
            m_before = o.before;
            m_hist = o.hist;
            emit previewChanged();
        }
        if (m_previewAgain) schedulePreview();
    });
    w->setFuture(QtConcurrent::run([base, r] {
        Out o;
        o.img = render(base, r);
        // "Before": the same turn and crop, nothing else, to compare with
        Recipe g;
        g.quarterTurns = r.quarterTurns; g.flipH = r.flipH; g.flipV = r.flipV; g.straighten = r.straighten;
        g.leanH = r.leanH; g.leanV = r.leanV; g.crop = r.crop;
        o.before = render(base, g);
        for (qreal v : Pictures::histogram(o.img.width() > 480 ? o.img.scaled(480, 480, Qt::KeepAspectRatio, Qt::FastTransformation) : o.img, 40)) o.hist << v;
        return o;
    }));
}

// ---- mark-up ---------------------------------------------------------------------------------

void EditSession::prepareMarkup()
{
    if (m_original.isNull()) return;
    const QString key = QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m_recipe.toMap())).toJson(QJsonDocument::Compact));
    if (m_markupReady && key == m_markupRecipe) return;
    m_markupReady = false;
    emit markupReadyChanged();
    m_busy = true;
    emit stateChanged();
    const QImage original = m_original;
    Recipe r = m_recipe;
    r.resize = QSize();
    auto *w = new QFutureWatcher<QImage>(this);
    connect(w, &QFutureWatcher<QImage>::finished, this, [this, w, key] {
        const QImage img = w->result();
        w->deleteLater();
        m_busy = false;
        emit stateChanged();
        if (img.isNull()) return;
        // The marks stay; the picture under them is the edited one at full size
        m_doc->setBackground(img);
        m_doc->setUnitScale(qMax<qreal>(1.0, qMax(img.width(), img.height()) / 1400.0));
        m_markupRecipe = key;
        m_markupReady = true;
        emit markupReadyChanged();
    });
    w->setFuture(QtConcurrent::run([original, r] { return render(original, r); }));
}

// ---- saving ----------------------------------------------------------------------------------

void EditSession::updateEstimate(const QVariantMap &options)
{
    if (m_preview.isNull() || m_original.isNull()) return;
    const quint64 ticket = ++m_estimateTicket;
    const SaveOptions o = optionsFrom(options, QString());
    const QImage original = m_original;
    Recipe r = m_recipe;
    const QSize full = resultSize();
    auto *w = new QFutureWatcher<QVariantList>(this);
    connect(w, &QFutureWatcher<QVariantList>::finished, this, [this, w, ticket] {
        const QVariantList v = w->result();
        w->deleteLater();
        if (ticket != m_estimateTicket || v.size() < 3) return;
        m_peekOriginal = v[1].value<QImage>();
        m_peekEncoded = v[2].value<QImage>();
        const qint64 bytes = v[0].toLongLong();
        m_estimate = QVariantMap{{"bytes", bytes}, {"text", bytes > 0 ? sizeText(bytes) : QString()}, {"rev", int(ticket)},
                                 {"was", sizeText(QFileInfo(m_path).size())}};
        emit estimateChanged();
    });
    w->setFuture(QtConcurrent::run([original, r, full, o] {
        // The 100% sample: a busy part of the result at full size (crop of the full render
        // would be slow; the sample comes from the original under the same tone)
        Recipe tone = r;
        tone.quarterTurns = 0; tone.flipH = tone.flipV = false; tone.straighten = 0; tone.leanH = tone.leanV = 0;
        tone.crop = QRectF(); tone.resize = QSize(); tone.spots.clear();
        const QRect pr = peekRect(original);
        const QImage sample = applyDetail(applyTone(original.copy(pr), tone), tone);
        const qint64 bytes = estimateSize(sample, full, o);
        QString err;
        const QByteArray enc = encode(sample, o, &err);
        const QImage back = QImage::fromData(enc);
        return QVariantList{bytes, sample, back.isNull() ? sample : back};
    }));
}

void EditSession::saveCopy(const QVariantMap &options)
{
    const QFileInfo fi(m_path);
    const SaveOptions o = optionsFrom(options, m_path);
    const SaveKind *k = saveKind(o.kind);
    QString name = options.value("name").toString().trimmed();
    if (name.isEmpty()) name = copyName(o.kind);
    QString target = fi.absolutePath() + '/' + name + '.' + (k ? k->suffix : QStringLiteral("jpg"));
    // Never over another file: "name 2", "name 3" …
    for (int n = 2; QFileInfo::exists(target) && n < 1000; ++n)
        target = fi.absolutePath() + '/' + name + ' ' + QString::number(n) + '.' + (k ? k->suffix : QStringLiteral("jpg"));
    if (!QFileInfo(fi.absolutePath()).isWritable())
        target = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + '/' + QFileInfo(target).fileName();
    finishSave(target, o, false);
}

void EditSession::replaceOriginal(const QVariantMap &options)
{
    SaveOptions o = optionsFrom(options, m_path);
    o.kind = replaceKind();
    finishSave(m_path, o, true);
}

QString EditSession::backupPathFor(const QString &path, QString *infoPath) const
{
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(QFileInfo(path).absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex());
    if (infoPath) *infoPath = originalsDir() + '/' + hash + ".json";
    return originalsDir() + '/' + hash + '.' + QFileInfo(path).suffix();
}

bool EditSession::hasBackup() const
{
    return !m_path.isEmpty() && QFileInfo::exists(backupPathFor(m_path));
}

QString EditSession::revertToOriginal(const QString &path)
{
    const QString p = path.isEmpty() ? m_path : path;
    QString info;
    const QString backup = backupPathFor(p, &info);
    if (!QFileInfo::exists(backup)) return tr("There's no original kept for this picture.");
    const QString tmp = p + QStringLiteral(".reverting");
    QFile::remove(tmp);
    if (!QFile::copy(backup, tmp)) return tr("The original couldn't be put back.");
    QFile::remove(p);
    if (!QFile::rename(tmp, p)) return tr("The original couldn't be put back.");
    QFile::remove(backup);
    QFile::remove(info);
    emit backupChanged();
    emit saved(p);
    emit message(tr("Back to the original"), QFileInfo(p).fileName());
    if (m_active && p == m_path) {
        m_recipe = Recipe();
        m_undo.clear();
        m_redo.clear();
        m_doc->clear();
        emit recipeChanged();
        loadOriginal(p);
    }
    return {};
}

void EditSession::pruneBackups()
{
    // Originals are kept 30 days after the last edit
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-30);
    QDirIterator it(originalsDir(), QDir::Files);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        if (fi.lastModified() < cutoff) QFile::remove(fi.absoluteFilePath());
    }
}

void EditSession::finishSave(const QString &target, const SaveOptions &o, bool replacing)
{
    if (m_original.isNull() || m_busy) return;
    m_busy = true;
    emit stateChanged();
    const QImage original = m_original;
    const Recipe r = m_recipe;
    const bool marks = m_doc->count() > 0;
    const QString path = m_path;
    // Only turned or flipped JPEGs: turned losslessly in the file, nothing saved again
    const bool lossless = replacing && !marks && r.geometryOnly() && o.kind == QLatin1String("jpeg");
    auto *w = new QFutureWatcher<QImage>(this);
    connect(w, &QFutureWatcher<QImage>::finished, this, [this, w, target, o, replacing, marks, lossless, path, r] {
        QImage img = w->result();
        w->deleteLater();
        QString err;
        if (replacing) {
            // Keep the original first, for Revert
            QString info;
            const QString backup = backupPathFor(path, &info);
            QDir().mkpath(originalsDir());
            if (!QFileInfo::exists(backup)) {
                QFile::copy(path, backup);
                QFile f(info);
                if (f.open(QIODevice::WriteOnly))
                    f.write(QJsonDocument(QJsonObject{{"path", path}, {"saved", QDateTime::currentDateTime().toString(Qt::ISODate)}}).toJson());
            }
        }
        if (lossless) {
            // Each quarter turn, then the flips, done on the file itself
            for (int i = 0; i < r.quarterTurns && err.isEmpty(); ++i) err = turnFile(path, Turn::Right);
            if (err.isEmpty() && r.flipH) err = turnFile(path, Turn::FlipAcross);
            if (err.isEmpty() && r.flipV) err = turnFile(path, Turn::FlipUpDown);
        } else {
            if (marks && !img.isNull()) {
                // The marks on the full-size edited picture
                const QImage before = m_doc->backgroundImage();
                QImage base = img;
                if (r.resize.isValid() && !r.resize.isEmpty()) {
                    // Marks were placed on the picture before resizing: draw them, then resize
                    Recipe nr = r;
                    nr.resize = QSize();
                    base = render(m_original, nr);
                }
                m_doc->setBackground(base);
                img = m_doc->renderImage();
                if (r.resize.isValid() && !r.resize.isEmpty()) img = resized(img, r.resize, r.sharpestResize);
                m_doc->setBackground(before);
            }
            err = img.isNull() ? tr("The picture couldn't be drawn.") : savePicture(img, target, o);
        }
        m_busy = false;
        emit stateChanged();
        if (!err.isEmpty()) {
            m_error = err;
            emit stateChanged();
            emit message(tr("Not saved"), err);
            return;
        }
        emit backupChanged();
        emit saved(target);
        emit message(replacing ? tr("Saved") : tr("Saved a copy"),
                     replacing ? tr("The original is kept: Revert to original puts it back.") : QFileInfo(target).fileName());
        // Done: back to looking
        m_active = false;
        m_doc->clear();
        m_markupReady = false;
        emit activeChanged();
        emit finished();
    });
    w->setFuture(QtConcurrent::run([original, r, lossless] { return lossless ? QImage() : render(original, r); }));
}

// ---- many at once ----------------------------------------------------------------------------

QVariantList EditSession::kinds() const
{
    QVariantList out;
    for (const SaveKind &k : saveKinds())
        out.append(QVariantMap{{"id", k.id}, {"name", k.name}, {"lossy", k.lossy}, {"available", k.available}, {"suffix", k.suffix}});
    return out;
}

void EditSession::startBatch(const QStringList &paths, const QVariantMap &options)
{
    if (m_batch.value("running").toBool() || paths.isEmpty()) return;
    BatchJob job;
    job.paths = paths;
    job.folder = options.value("folder").toString();
    if (job.folder.isEmpty()) job.folder = QFileInfo(paths.first()).absolutePath() + '/' + tr("%1 (converted)").arg(QDir(QFileInfo(paths.first()).absolutePath()).dirName());
    job.pattern = options.value("pattern", "{name}").toString();
    job.longestSide = options.value("longest", 0).toInt();
    job.upright = options.value("upright", true).toBool();
    job.save = optionsFrom(options, QString());
    m_batchStop = false;
    m_batch = QVariantMap{{"running", true}, {"done", 0}, {"total", int(paths.size())}, {"folder", job.folder}, {"text", QString()}, {"failed", 0}};
    emit batchChanged();
    auto *w = new QFutureWatcher<BatchResult>(this);
    connect(w, &QFutureWatcher<BatchResult>::finished, this, [this, w] {
        const BatchResult r = w->result();
        w->deleteLater();
        m_batch["running"] = false;
        m_batch["done"] = r.done;
        m_batch["failed"] = r.failed;
        m_batch["text"] = tr("%1 in, %2 out").arg(sizeText(r.bytesIn), sizeText(r.bytesOut));
        m_batch["errors"] = r.errors;
        emit batchChanged();
        emit message(r.failed ? tr("%n converted, some not", nullptr, r.done) : tr("%n converted", nullptr, r.done), m_batch.value("folder").toString());
    });
    w->setFuture(QtConcurrent::run([this, job] {
        return runBatch(job, m_batchStop, [this](int done, int total, const QString &, const QString &) {
            QMetaObject::invokeMethod(this, [this, done, total] {
                m_batch["done"] = done;
                m_batch["total"] = total;
                emit batchChanged();
            }, Qt::QueuedConnection);
        });
    }));
}

void EditSession::stopBatch()
{
    m_batchStop = true;
}

// ---- the peek's pictures ---------------------------------------------------------------------

EditProvider::EditProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage EditProvider::requestImage(const QString &id, QSize *size, const QSize &)
{
    EditSession *s = EditSession::current();
    QImage img = s ? s->peek(id.startsWith(QLatin1String("peek-saved"))) : QImage();
    if (img.isNull()) img = QImage(2, 2, QImage::Format_RGB32), img.fill(Qt::gray);
    if (size) *size = img.size();
    return img;
}
}
