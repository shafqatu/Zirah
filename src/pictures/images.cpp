#include "images.h"

#include "app.h"
#include "editengine.h"
#include "loader.h"

#include <QCache>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QMutex>
#include <QPainter>
#include <QRunnable>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <atomic>
#include <memory>

namespace Pictures
{
namespace
{
QMutex g_memLock;
QCache<QString, QImage> &memory()
{
    static QCache<QString, QImage> c(64 * 1024);   // KB: about 64 MB
    return c;
}

QString cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/thumbnails";
}

QImage fromDisk(const QString &file, qint64 mtime)
{
    QImageReader reader(file);
    if (!reader.canRead() || reader.text("Thumb::MTime") != QString::number(mtime)) return {};
    return reader.read();
}

void toDisk(QImage image, const QString &file, const QString &uri, qint64 mtime, qint64 size)
{
    const QString dir = QFileInfo(file).path();
    if (!QDir().mkpath(dir)) return;
    QFile::setPermissions(cacheRoot(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    image.setText("Thumb::URI", uri);
    image.setText("Thumb::MTime", QString::number(mtime));
    image.setText("Thumb::Size", QString::number(size));
    image.setText("Software", "Zirah Pictures");
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly)) return;
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (image.save(&out, "PNG")) out.commit();
    else out.cancelWriting();
}

QImage g_lookSource;
QMutex g_lookLock;
}

QImage cachedThumbnail(const QString &path, int want)
{
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable()) return {};
    const int edge = want <= 256 ? 256 : want <= 512 ? 512 : qMin(want, 1600);
    const qint64 mtime = info.lastModified().toSecsSinceEpoch();
    const QString key = info.absoluteFilePath() + '|' + QString::number(mtime) + '|' + QString::number(edge);
    {
        QMutexLocker lock(&g_memLock);
        if (QImage *hit = memory().object(key)) return *hit;
    }
    const QString uri = QString::fromUtf8(QUrl::fromLocalFile(info.absoluteFilePath()).toEncoded());
    const QString file = cacheRoot() + (edge <= 256 ? "/large/" : "/x-large/")
                         + QString::fromLatin1(QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex()) + ".png";
    const bool cacheable = edge <= 512 && !info.absoluteFilePath().startsWith(cacheRoot() + "/");
    QImage img = cacheable ? fromDisk(file, mtime) : QImage();
    if (img.isNull()) {
        img = thumbnail(path, edge);
        if (!img.isNull() && cacheable) toDisk(img, file, uri, mtime, info.size());
    }
    if (img.isNull()) return {};
    img = img.convertToFormat(img.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    QMutexLocker lock(&g_memLock);
    memory().insert(key, new QImage(img), qMax<qsizetype>(1, img.sizeInBytes() / 1024));
    return img;
}

// ---- thumbnails, off the window's thread -----------------------------------------------------

namespace
{
class ThumbResponse : public QQuickImageResponse, public QRunnable
{
  public:
    ThumbResponse(const QString &path, QSize requested) : m_path(path), m_requested(requested) { setAutoDelete(false); }
    void run() override
    {
        if (!m_cancelled) {
            const int want = qMax(m_requested.width(), m_requested.height());
            QImage img = cachedThumbnail(m_path, want > 0 ? want : 256);
            if (!img.isNull() && m_requested.isValid() && !m_requested.isEmpty() && (img.width() > m_requested.width() || img.height() > m_requested.height()))
                img = img.scaled(m_requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            m_image = img;
        }
        emit finished();
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    void cancel() override { m_cancelled = true; }

  private:
    QString m_path;
    QSize m_requested;
    QImage m_image;
    std::atomic_bool m_cancelled{false};
};
}

QQuickImageResponse *ThumbProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    // <mtime>/<percent-encoded path>: the mtime makes a changed file draw again
    const QString path = QUrl::fromPercentEncoding(id.section('/', 1).toUtf8());
    auto *r = new ThumbResponse(path, requestedSize);
    static QThreadPool pool;
    static const bool once = [] { pool.setMaxThreadCount(qMax(2, QThread::idealThreadCount() - 1)); return true; }();
    Q_UNUSED(once);
    pool.start(r);
    QObject::connect(r, &QQuickImageResponse::finished, r, [] {}, Qt::QueuedConnection);
    return r;
}

// ---- looks ---------------------------------------------------------------------------------

LookProvider::LookProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

void LookProvider::setSource(const QImage &small)
{
    QMutexLocker lock(&g_lookLock);
    g_lookSource = small;
}

QImage LookProvider::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    QImage src;
    {
        QMutexLocker lock(&g_lookLock);
        src = g_lookSource;
    }
    if (src.isNull()) {
        if (size) *size = QSize(1, 1);
        return QImage(1, 1, QImage::Format_RGB32);
    }
    if (requested.isValid() && !requested.isEmpty()) src = src.scaled(requested * 2, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const QImage out = lookTile(src, id.section('/', 0, 0));
    if (size) *size = out.size();
    return out;
}

namespace
{
QMutex g_frameLock;
QString g_framePath;
QList<QImage> g_frames;
}

FrameProvider::FrameProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

void FrameProvider::setFrames(const QString &path, const QList<QImage> &small)
{
    QMutexLocker lock(&g_frameLock);
    g_framePath = path;
    g_frames = small;
}

QImage FrameProvider::requestImage(const QString &id, QSize *size, const QSize &)
{
    const int i = id.section('/', 0, 0).toInt();
    const QString path = QUrl::fromPercentEncoding(id.section('/', 1).toUtf8());
    QImage img;
    {
        QMutexLocker lock(&g_frameLock);
        if (path == g_framePath && i >= 0 && i < g_frames.size()) img = g_frames.at(i);
    }
    if (img.isNull()) { img = QImage(2, 2, QImage::Format_RGB32); img.fill(Qt::gray); }
    if (size) *size = img.size();
    return img;
}

CheckerProvider::CheckerProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage CheckerProvider::requestImage(const QString &id, QSize *size, const QSize &)
{
    // id: <square px>/<light>/<dark>
    const int sq = qBound(2, id.section('/', 0, 0).toInt(), 64);
    const QColor light(id.section('/', 1, 1).isEmpty() ? QStringLiteral("#FFFFFF") : '#' + id.section('/', 1, 1));
    const QColor dark(id.section('/', 2, 2).isEmpty() ? QStringLiteral("#D8DDE4") : '#' + id.section('/', 2, 2));
    QImage img(sq * 2, sq * 2, QImage::Format_RGB32);
    img.fill(light);
    QPainter p(&img);
    p.fillRect(0, 0, sq, sq, dark);
    p.fillRect(sq, sq, sq, sq, dark);
    if (size) *size = img.size();
    return img;
}
}
