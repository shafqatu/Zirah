#pragma once
// The shots: photos in Pictures › Camera (JPEG) and films in Videos › Camera
// (WebM), today's listed beside the picture. Small pictures of them come from
// "image://shots/<path>": a photo scaled down, a film's first picture (its
// poster, kept in ~/.cache/zirah-camera/posters when it was filmed, or read
// from the film).
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QVariantList>

namespace Cam
{
QString photosFolder();
QString filmsFolder();
QString postersFolder();
// A new name for a shot taken now: "Photo 2026-12-06 10.24.11.jpg"
QString newShotPath(bool film);
// A film's first picture and its length in seconds (FFmpeg)
QImage filmPicture(const QString &path, double *seconds = nullptr);

class Shots : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList today READ today NOTIFY changed)
    Q_PROPERTY(int photosToday READ photosToday NOTIFY changed)
    Q_PROPERTY(int filmsToday READ filmsToday NOTIFY changed)
    Q_PROPERTY(QVariantMap last READ last NOTIFY changed)

  public:
    explicit Shots(QObject *parent = nullptr);
    // [{path, url, video, length ("0:42"), time ("10:24"), name}], newest first
    QVariantList today() const { return m_today; }
    int photosToday() const { return m_photos; }
    int filmsToday() const { return m_films; }
    // The newest shot of any day: {path, url, video, when ("10:21" or "Yesterday")}
    QVariantMap last() const { return m_last; }
    void refresh();
    void setDemo(const QVariantList &today, const QVariantMap &last);

  signals:
    void changed();

  private:
    QFileSystemWatcher m_watch;
    QVariantList m_today;
    QVariantMap m_last;
    int m_photos = 0, m_films = 0;
    bool m_demo = false;
};

class ShotPictures : public QQuickImageProvider
{
  public:
    ShotPictures() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
};
}
