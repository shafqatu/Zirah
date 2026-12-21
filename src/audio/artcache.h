#pragma once
// Cover art, as the sealed scanner made it: two JPEGs per picture, 512 px
// and 128 px, in ~/.cache/zirah/audio/art/<sha1 of the original>-{512,128}.jpg.
// QML shows them through the image provider image://audioart/<key>/<size>;
// MPRIS hands out the 512 px file itself.
#include <QJsonObject>
#include <QQuickImageProvider>
#include <QString>

namespace Audio::ArtCache
{
/** The cache folder */
QString folder();
/** A picture's file at 512 or 128 px ("" for a key that isn't one) */
QString file(const QString &key, int size);
bool has(const QString &key);
/** Saves the scanner's "art" object (large and small, base64) when it isn't kept yet. */
bool store(const QJsonObject &art);
/** Saves a picture decoded in the app (one the person chose for a song). The key it got, or "". */
QString storeImage(const QImage &image, const QByteArray &original);
/** image://audioart/<key>/<size>, or "" when there's no picture */
QString url(const QString &key, int size);
/** file:///…-512.jpg, or "" (for MPRIS) */
QString fileUrl(const QString &key);
bool validKey(const QString &key);
}

namespace Audio
{
// image://audioart/<key>/<size>: the cached JPEG closest to the size asked for
class ArtProvider : public QQuickImageProvider
{
  public:
    ArtProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};
}
