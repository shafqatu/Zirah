#pragma once
// The desktop's wallpaper only on the graphics card ("image://wallpaper/PATH",
// Wallpaper.qml's keepOnce, the shell's ScreenDesktop.qml).
//
// Qt keeps a picture an Image has loaded in memory as well as on the card, to
// put it there again if the card's copy is lost: at 2560x1600 that was 16 MB
// for each screen, as long as the shell runs (docs/design.md, "Less power and
// less memory"). Here the copy goes once it's on the card, and the picture is
// read from its file again in the rare case Qt asks for it a second time.
// It's decoded at the size and in the format Image itself uses
// (sourceSize with PreserveAspectCrop, premultiplied), so it looks the same.
#include <QImage>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>
#include <QQuickImageProvider>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QSGTexture>
#include <QUrl>

namespace zirah
{
/** The picture at PATH covering REQUESTED (scaled up or down, its shape kept), as Image decodes it. */
inline QImage decodeWallpaper(const QString &path, const QSize &requested)
{
    QImageReader reader(path);
    const QSize own = reader.size();
    if (own.width() > 0 && own.height() > 0 && (requested.width() > 0 || requested.height() > 0)) {
        qreal ratio = requested.width() > 0 ? qreal(requested.width()) / own.width() : 0;
        if (requested.height() > 0) ratio = qMax(ratio, qreal(requested.height()) / own.height());
        reader.setScaledSize(QSize(qRound(own.width() * ratio), qRound(own.height() * ratio)));
    }
    QImage image = reader.read();
    if (!image.isNull() && image.format() != QImage::Format_ARGB32_Premultiplied && image.format() != QImage::Format_RGB32)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    return image;
}

class WallpaperTexture : public QQuickTextureFactory
{
  public:
    WallpaperTexture(const QString &path, const QSize &requested, QImage image)
        : m_path(path), m_requested(requested), m_size(image.size()), m_image(std::move(image)) {}

    /** On the drawing thread, once for each scene graph: the copy in memory goes to the card and is let go. */
    QSGTexture *createTexture(QQuickWindow *window) const override
    {
        QImage image;
        {
            QMutexLocker hold(&m_lock);
            image.swap(m_image);
        }
        if (image.isNull()) image = decodeWallpaper(m_path, m_requested);
        if (image.isNull()) {
            // Gone since (moved, deleted): nothing over the theme's plain colour, and not read again each frame
            image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
        }
        return window->createTextureFromImage(image, QQuickWindow::TextureCanUseAtlas);
    }
    QSize textureSize() const override { return m_size; }
    int textureByteCount() const override { return m_size.width() * m_size.height() * 4; }
    /** Seldom asked for, and allowed to be slow (QQuickTextureFactory::image) */
    QImage image() const override
    {
        {
            QMutexLocker hold(&m_lock);
            if (!m_image.isNull()) return m_image;
        }
        return decodeWallpaper(m_path, m_requested);
    }

  private:
    const QString m_path;
    const QSize m_requested;
    const QSize m_size;
    mutable QMutex m_lock;
    mutable QImage m_image;
};

/** "image://wallpaper/" + encodeURIComponent(an absolute path); asynchronous Images ask in Qt's loading thread */
class WallpaperImages : public QQuickImageProvider
{
  public:
    WallpaperImages() : QQuickImageProvider(QQuickImageProvider::Texture) {}
    QQuickTextureFactory *requestTexture(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        const QString path = QUrl::fromPercentEncoding(id.toUtf8());
        if (!path.startsWith(u'/')) return nullptr;
        QImage image = decodeWallpaper(path, requestedSize);
        if (image.isNull()) return nullptr;
        if (size) *size = image.size();
        return new WallpaperTexture(path, requestedSize, std::move(image));
    }
};
}
