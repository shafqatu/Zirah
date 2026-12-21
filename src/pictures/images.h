#pragma once
// Pictures for the window, made off the window's thread:
//   image://thumb/<mtime ms>/<percent-encoded path>   the strip's and grid's tiles, kept in the
//                                                     freedesktop.org cache (~/.cache/thumbnails),
//                                                     shared with Files
//   image://look/<id>/<rev>                           the picture being edited with a look (Looks)
//   image://checker/<square>/<light>/<dark>           see-through checks under a picture with alpha
//   image://frame/<i>/<path>, image://print/<rev>     a moving picture's frames; the Print sheet's page
#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QQuickImageProvider>

namespace Pictures
{
class ThumbProvider : public QQuickAsyncImageProvider
{
  public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};

// A thumbnail at most `edge` pixels, from the shared cache or made and kept there.
// Used by the provider and by `zirah-pictures --thumbnail` (Files' previews).
QImage cachedThumbnail(const QString &path, int edge);

class LookProvider : public QQuickImageProvider
{
  public:
    LookProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
    static void setSource(const QImage &small);   // the picture being edited, small
};

// image://frame/<i>/<percent-encoded path>: a moving picture's frames, small (FramesBar)
class FrameProvider : public QQuickImageProvider
{
  public:
    FrameProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
    static void setFrames(const QString &path, const QList<QImage> &small);
};

class CheckerProvider : public QQuickImageProvider
{
  public:
    CheckerProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
}
