#pragma once
// Media keys and "now playing" for the rest of the desktop: the MPRIS D-Bus
// interfaces (org.mpris.MediaPlayer2 and .Player) as
// org.mpris.MediaPlayer2.zirah_audio. The shell's top bar shows the song
// from here (title, artist, album, the 512 px cover as a file), and
// zirah-media sends the keyboard's media keys here. Adapted from Zirah
// Video's (src/video/mpris.*): Shuffle, LoopStatus, Rate and Volume can be
// set, and the queue gives Next and Previous.
#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QVariantMap>

namespace Audio
{
class AudioApp;

class Mpris : public QObject
{
    Q_OBJECT
  public:
    explicit Mpris(AudioApp *app);
    bool registerOnBus();
    AudioApp *app() const { return m_app; }
    void notify(const QString &interface, const QVariantMap &changed);

  private:
    AudioApp *m_app;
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
    QString identity() const { return QStringLiteral("Zirah Audio"); }
    QString desktopEntry() const { return QStringLiteral("org.zirah.Audio"); }
    QStringList schemes() const { return {QStringLiteral("file")}; }
    QStringList mimeTypes() const;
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
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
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
    void setLoopStatus(const QString &status);
    double rate() const;
    void setRate(double r);
    bool shuffle() const;
    void setShuffle(bool on);
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double v);
    qlonglong position() const;
    double minimumRate() const { return 0.5; }
    double maximumRate() const { return 2.0; }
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
