#include "thumbnails.h"
#include "officepeek.h"
#include "pdfpreview.h"

#include <QCache>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>
#include <QMutex>
#include <QProcess>
#include <QRunnable>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <atomic>
#include <memory>

namespace
{
// Pictures past this many pixels aren't decoded for a preview (a 120 MP
// photo still is; a crafted 50 000 × 50 000 PNG isn't).
constexpr qint64 kMaxPixels = 120'000'000;

QThreadPool *makers()
{
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(3);
        return p;
    }();
    return pool;
}

struct MemoryCache
{
    QMutex lock;
    QCache<QString, QImage> images{96 * 1024};   // cost in KB: about 96 MB
};
MemoryCache &memory()
{
    static MemoryCache cache;
    return cache;
}

QString cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/thumbnails";
}

// The freedesktop.org sizes: large is 256 px, x-large 512 px
QString bucketDir(int edge)
{
    return cacheRoot() + (edge <= 256 ? "/large" : "/x-large");
}

// The everyday kinds Files reads itself. Everything rarer (HEIC, AVIF, JPEG XL,
// camera raw, PSD, TIFF, EXR …) is read by Zirah Pictures' walled reader
// (`zirah-pictures --thumbnail`, behind its AppArmor profile: no network, no
// secrets), so a booby-trapped picture never runs code inside Files.
bool readsItself(const QString &path)
{
    static QMimeDatabase mimes;
    static const QStringList everyday{"image/jpeg", "image/png", "image/gif", "image/bmp", "image/webp", "image/x-icon", "image/vnd.microsoft.icon"};
    return everyday.contains(mimes.mimeTypeForFile(path).name());
}

QImage walledPicture(const QString &path, int edge)
{
    const QString reader = QStandardPaths::findExecutable(QStringLiteral("zirah-pictures"));
    if (reader.isEmpty()) return {};          // no walled reader: no preview, rather than reading it here
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/zirah-files-previews";
    QDir().mkpath(dir);
    const QString out = dir + '/' + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex()) + '-' + QString::number(edge) + ".png";
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(reader, {QStringLiteral("--thumbnail"), path, out, QString::number(edge)});
    QImage image;
    if (p.waitForFinished(20000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) image.load(out, "PNG");
    else p.kill();
    QFile::remove(out);
    return image;
}

// A picture from inside a video, by Zirah Video's own thumbnailer (behind its
// AppArmor walls, like the pictures above)
QImage videoFrame(const QString &path, int edge)
{
    const QString player = QStandardPaths::findExecutable(QStringLiteral("zirah-video"));
    if (player.isEmpty()) return {};
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/zirah-files-previews";
    QDir().mkpath(dir);
    const QString out = dir + '/' + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex()) + "-v" + QString::number(edge) + ".png";
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(player, {QStringLiteral("--thumbnail"), path, out, QStringLiteral("--width"), QString::number(edge)});
    QImage image;
    if (p.waitForFinished(20000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) image.load(out, "PNG");
    else p.kill();
    QFile::remove(out);
    return image;
}

QImage readPicture(const QString &path, int edge)
{
    if (!readsItself(path)) return walledPicture(path, edge);
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setAllocationLimit(512);   // MB
    const QSize size = reader.size();
    if (size.isValid()) {
        if (qint64(size.width()) * size.height() > kMaxPixels) return {};
        if (size.width() > edge || size.height() > edge) reader.setScaledSize(size.scaled(edge, edge, Qt::KeepAspectRatio));
    }
    QImage image = reader.read();
    if (image.isNull()) return {};
    if (image.width() > edge || image.height() > edge) image = image.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image;
}

// A PDF's first page, from Zirah's safe reader: Files parses no PDF itself
QImage make(const QString &path, int edge, const std::atomic_bool *cancelled)
{
    static QMimeDatabase mimes;
    if (mimes.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name() == QLatin1String("application/pdf"))
        return pdfpreview::page(path, 0, edge, false, cancelled);
    if (mimes.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name().startsWith(QLatin1String("video/"))) return videoFrame(path, edge);
    // Word, Excel, PowerPoint and OpenDocument files: their first page, from
    // Zirah Office's sealed reader (the picture the file carries, or a page
    // drawn from its words); Files parses none of them itself
    if (!officepeek::kindOf(path).isEmpty()) return officepeek::thumbnail(path, edge, cancelled);
    return readPicture(path, edge);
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
    image.setText("Software", "Zirah Files");
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly)) return;
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (image.save(&out, "PNG")) out.commit();
    else out.cancelWriting();
}

class Maker : public QObject, public QRunnable
{
    Q_OBJECT
  public:
    Maker(const QString &path, const QSize &requested, bool gray, std::shared_ptr<std::atomic_bool> cancelled)
        : m_path(path), m_requested(requested), m_gray(gray), m_cancelled(std::move(cancelled))
    {
    }

    void run() override
    {
        if (m_cancelled->load()) {
            emit done({});
            return;
        }
        const QFileInfo info(m_path);
        if (!info.isFile() || !info.isReadable()) {
            emit done({});
            return;
        }
        // Previews up to 256 px share the "large" size, up to 512 "x-large";
        // anything bigger (the details pane on a large screen) is drawn for it alone
        const int want = std::max(m_requested.width(), m_requested.height());
        const int edge = want <= 0 || want <= 256 ? 256 : (want <= 512 ? 512 : std::min(want, 1600));
        const qint64 mtime = info.lastModified().toSecsSinceEpoch();
        const QString key = m_path + '|' + QString::number(mtime) + '|' + QString::number(edge);

        QImage image;
        {
            QMutexLocker lock(&memory().lock);
            if (QImage *hit = memory().images.object(key)) image = *hit;
        }
        if (image.isNull()) {
            const QString uri = QString::fromUtf8(QUrl::fromLocalFile(info.absoluteFilePath()).toEncoded());
            const QString file = bucketDir(edge) + "/" + QString::fromLatin1(QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex()) + ".png";
            const bool cacheable = edge <= 512 && !info.absoluteFilePath().startsWith(cacheRoot() + "/");
            if (cacheable) image = fromDisk(file, mtime);
            if (image.isNull() && !m_cancelled->load()) {
                image = make(m_path, edge, m_cancelled.get());
                if (!image.isNull() && cacheable) toDisk(image, file, uri, mtime, info.size());
            }
            if (!image.isNull()) {
                image = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
                QMutexLocker lock(&memory().lock);
                memory().images.insert(key, new QImage(image), std::max<qsizetype>(1, image.sizeInBytes() / 1024));
            }
        }
        if (!image.isNull() && m_requested.isValid() && !m_requested.isEmpty()
            && (image.width() > m_requested.width() || image.height() > m_requested.height()))
            image = image.scaled(m_requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (!image.isNull() && m_gray) {
            // Mono: black and white like everything else in it
            QImage gray = image.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32_Premultiplied);
            if (image.hasAlphaChannel()) gray.setAlphaChannel(image.convertToFormat(QImage::Format_Alpha8));
            image = gray;
        }
        emit done(image);
    }

  signals:
    void done(const QImage &image);

  private:
    QString m_path;
    QSize m_requested;
    bool m_gray = false;
    std::shared_ptr<std::atomic_bool> m_cancelled;
};

class Response : public QQuickImageResponse
{
    Q_OBJECT
  public:
    Response(const QString &path, const QSize &requested, bool gray)
    {
        auto *maker = new Maker(path, requested, gray, m_cancelled);
        maker->setAutoDelete(true);
        connect(maker, &Maker::done, this, &Response::finish);
        makers()->start(maker);
    }
    QQuickTextureFactory *textureFactory() const override
    {
        return m_image.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override { return m_image.isNull() ? QStringLiteral("no preview") : QString(); }
    void cancel() override { m_cancelled->store(true); }

  private slots:
    void finish(const QImage &image)
    {
        m_image = image;
        emit finished();
    }

  private:
    QImage m_image;
    std::shared_ptr<std::atomic_bool> m_cancelled = std::make_shared<std::atomic_bool>(false);
};
}

QImage drawPreview(const QString &path, int edge)
{
    return make(path, edge, nullptr);
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    // "<mtime>[g]/<percent-encoded path>": the mtime only tells QML a changed
    // file is a new picture; "g" asks for it in greys (Mono)
    const int slash = id.indexOf('/');
    const bool gray = slash > 0 && id.at(slash - 1) == QLatin1Char('g');
    const QString path = QUrl::fromPercentEncoding(id.mid(slash + 1).toUtf8());
    return new Response(path, requestedSize, gray);
}

#include "thumbnails.moc"
