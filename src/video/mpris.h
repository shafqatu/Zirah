#pragma once
// Media keys and "now playing" for the rest of the desktop: the MPRIS D-Bus
// interfaces (org.mpris.MediaPlayer2 and .Player) as
// org.mpris.MediaPlayer2.zirah_video. Whatever listens (the shell, a
// headphone button) can play, pause, skip and see what's playing.
#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QVariantMap>

namespace Video
{
class VideoApp;

class Mpris : public QObject
{
    Q_OBJECT
  public:
    explicit Mpris(VideoApp *app);
    bool registerOnBus();
    VideoApp *app() const { return m_app; }
    void notify(const QString &interface, const QVariantMap &changed);

  private:
    VideoApp *m_app;
};

class MprisRoot : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit)
    Q_PROPERTY(bool CanRaise READ canRaise)
    Q_PROPERTY(bool HasTrackList READ hasTrackList)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ schemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ mimeTypes)
  public:
    explicit MprisRoot(Mpris *parent) : QDBusAbstractAdaptor(parent), m(parent) {}
    bool canQuit() const { return true; }
    bool canRaise() const { return true; }
    bool hasTrackList() const { return false; }
    QString identity() const { return QStringLiteral("Zirah Video"); }
    QString desktopEntry() const { return QStringLiteral("org.zirah.Video"); }
    QStringList schemes() const { return {QStringLiteral("file")}; }
    QStringList mimeTypes() const { return {}; }
  public slots:
    void Raise();
    void Quit();
  private:
    Mpris *m;
};

class MprisPlayer : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ minimumRate)
    Q_PROPERTY(double MaximumRate READ maximumRate)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl)
  public:
    explicit MprisPlayer(Mpris *parent);
    QString playbackStatus() const;
    QString loopStatus() const;
    double rate() const;
    void setRate(double r);
    bool shuffle() const { return false; }
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double v);
    qlonglong position() const;
    double minimumRate() const { return 0.25; }
    double maximumRate() const { return 4.0; }
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const { return canPlay(); }
    bool canSeek() const { return canPlay(); }
    bool canControl() const { return true; }
  public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong offset);
    void SetPosition(const QDBusObjectPath &track, qlonglong position);
    void OpenUri(const QString &uri);
  signals:
    void Seeked(qlonglong position);
  private:
    Mpris *m;
};
}
