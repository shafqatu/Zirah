#pragma once
// Zirah Audio as a whole, for QML (the singleton AudioApp): the player, the
// queue, the library, the lyrics, the sleep timer and Cast, the song playing
// now, the settings (~/.config/zirah/audio.json), the queue kept between
// runs (~/.local/state/zirah/audio/queue.json), files opened from
// elsewhere, MPRIS and the D-Bus service org.zirah.Audio.
#include "castlink.h"
#include "library.h"
#include "lyrics.h"
#include "player.h"
#include "queue.h"
#include "sleeptimer.h"

#include <QDBusContext>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

namespace Audio
{
class Mpris;
class ScanClient;

class AudioApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AudioApp)
    QML_SINGLETON
    Q_PROPERTY(Audio::Player *player READ player CONSTANT)
    Q_PROPERTY(Audio::QueueModel *queue READ queue CONSTANT)
    Q_PROPERTY(Audio::Library *library READ library CONSTANT)
    Q_PROPERTY(Audio::Lyrics *lyrics READ lyrics CONSTANT)
    Q_PROPERTY(Audio::SleepTimer *sleep READ sleep CONSTANT)
    Q_PROPERTY(Audio::CastLink *cast READ cast CONSTANT)
    // The song now: Song::toMap() (path, title, artist, album, artUrl, artUrlLarge, quality, loved, inLibrary…)
    // and canAddToLibrary (a file from outside the library's folders); {} when nothing
    Q_PROPERTY(QVariantMap nowPlaying READ nowPlaying NOTIFY nowPlayingChanged)
    Q_PROPERTY(bool casting READ casting NOTIFY castingChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)           // here, or on the device cast to
    Q_PROPERTY(double position READ position NOTIFY positionChanged)      // here, or on the device
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)                       // --screenshot: theme, dark, step
    Q_PROPERTY(QString title READ title NOTIFY nowPlayingChanged)         // the window's title
    Q_PROPERTY(QString queueFrom READ queueFrom NOTIFY queueFromChanged)  // what the queue was made from ("Slow Rivers")

  public:
    static AudioApp *instance();
    static AudioApp *create(QQmlEngine *, QJSEngine *);
    /** Tests and screenshots leave the person's files alone */
    static void setPersist(bool on);

    Player *player() const { return m_player; }
    QueueModel *queue() const { return m_queue; }
    Library *library() const { return m_library; }
    Lyrics *lyrics() const { return m_lyrics; }
    SleepTimer *sleep() const { return m_sleep; }
    CastLink *cast() const { return m_cast; }
    Mpris *mpris() const { return m_mpris; }
    QVariantMap nowPlaying() const { return m_nowPlaying; }
    bool casting() const { return m_cast->active(); }
    bool castPaused() const { return m_cast->paused(); }
    bool playing() const { return m_demoActive ? true : casting() ? !m_cast->paused() : m_player->playing(); }
    double position() const { return m_demoActive ? m_demoPosition : casting() ? m_cast->position() : m_player->position(); }
    QString queueFrom() const { return m_queueFrom; }
    double duration() const;
    QVariantMap settings() const { return m_settings; }
    QVariantMap demo() const { return m_demo; }
    void setDemo(const QVariantMap &demo) { m_demo = demo; }
    /** --screenshot: a library, a queue and a song playing, as the design's step shows them
     *  (rows only: none of the files are there, and nothing plays) */
    void setUpDemo(const QString &step);
    QString title() const;

    /** Opens the library (and scans), then plays `paths` or puts back the queue as it was */
    void start(const QStringList &paths);

    // ---- playing (here, or on the device cast to) ----
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setPaused(bool on);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void seekBy(double seconds) { seekTo(position() + seconds); }

    // ---- what to play ----
    /** `from`: what the queue is made from, for "Up next · from …" */
    Q_INVOKABLE void play(const QStringList &paths, int index = 0, const QString &from = QString());
    Q_INVOKABLE void shufflePlay(const QStringList &paths, const QString &from = QString());
    Q_INVOKABLE void playNext(const QStringList &paths);
    Q_INVOKABLE void addToQueue(const QStringList &paths);
    Q_INVOKABLE void playAlbum(qint64 albumId, int index = 0, bool shuffled = false);
    Q_INVOKABLE void playArtist(qint64 artistId, bool shuffled = false);
    Q_INVOKABLE void playPlaylist(const QString &playlist, int index = 0, bool shuffled = false);
    /** Files from the command line, D-Bus or MPRIS: played at once as the queue, the library left as it is
     *  (playlist files among them are played as their songs) */
    Q_INVOKABLE void openFiles(const QStringList &paths);
    /** File › Open…: the desktop's file chooser (the portal, drawn as Files); the chosen files play as openFiles */
    Q_INVOKABLE void chooseFiles();

    // ---- songs ----
    Q_INVOKABLE void toggleLoved(const QString &path);
    Q_INVOKABLE bool isLoved(const QString &path) const { return m_library->isLoved(path); }
    Q_INVOKABLE bool inLibrary(const QString &path) const { return m_library->inLibrary(path); }
    /** A file from elsewhere, copied into ~/Music: its new path, or "" */
    Q_INVOKABLE QString addToLibrary(const QString &path);
    Q_INVOKABLE void showInFiles(const QString &path);
    Q_INVOKABLE QVariantMap songInfo(const QString &path) const { return m_queue->song(path).toMap(); }
    /** Pictures to choose a cover from: beside the songs, then in Pictures and Downloads [{name, path, folder}] */
    Q_INVOKABLE QVariantList pictureFiles(const QStringList &songPaths) const;

    // ---- settings ----
    /** volume, muted, replayGain, preamp, eqPreset, eqCustom, speed, device, repeat, shuffle, folders, … */
    Q_INVOKABLE void set(const QString &key, const QVariant &value);

    // ---- for QML ----
    Q_INVOKABLE QString clock(double seconds) const;
    Q_INVOKABLE QString artUrl(const QString &key, int size = 512) const;
    /** Ends the app (closing the window keeps the music playing) */
    Q_INVOKABLE void quit();

    // ---- between runs ----
    void saveQueue();
    void restoreQueue();
    static QString settingsPath();
    static QString queuePath();

  private slots:
    void onFilesChosen(uint response, const QVariantMap &results);

  signals:
    void nowPlayingChanged();
    void castingChanged();
    void playingChanged();
    void positionChanged();
    void durationChanged();
    void settingsChanged();
    void queueFromChanged();
    void raiseRequested();
    void toast(const QString &title, const QString &text);

  private:
    explicit AudioApp(QObject *parent = nullptr);
    void loadSettings();
    void saveSettings();
    void applySettings();
    void updateNowPlaying();
    void readOutside(const QStringList &paths);
    void countIfPlayed();

    Player *m_player = nullptr;
    Library *m_library = nullptr;
    QueueModel *m_queue = nullptr;
    Lyrics *m_lyrics = nullptr;
    SleepTimer *m_sleep = nullptr;
    CastLink *m_cast = nullptr;
    Mpris *m_mpris = nullptr;
    ScanClient *m_outsideScanner = nullptr;
    QVariantMap m_settings, m_demo, m_nowPlaying;
    QTimer m_saveQueue, m_saveSettings;
    qint64 m_countedEntry = -1;   // the queue entry whose play was counted
    qint64 m_playingEntry = -1;
    bool m_wasCasting = false;
    QString m_queueFrom;
    bool m_demoActive = false;
    bool m_choosing = false;   // the file chooser is open (chooseFiles)
    double m_demoPosition = 0, m_demoDuration = 0;
    void setQueueFrom(const QString &from);
};

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Audio")

  public:
    explicit Service(AudioApp *app);
    bool registerOnBus();

  public slots:
    Q_SCRIPTABLE bool Open(const QStringList &paths);
    Q_SCRIPTABLE void Activate();

  private:
    AudioApp *m_app;
};
}
