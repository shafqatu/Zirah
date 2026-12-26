#pragma once
// The mpv core behind Zirah Video: one per app, shared by the window's video
// and the picture-in-picture window (only one of them draws at a time: an
// mpv core takes one render context). Everything QML shows is a property
// here, kept up to date from mpv's property observers; everything it does is
// an invokable here.
//
// Safety: a local file is opened with FFmpeg's network protocols switched off
// and with references (playlists, EDL, chapters in other files) not followed,
// so nothing in a file can make the player go online. Web addresses play only
// when someone opens one (openAddress).
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QRect>
#include <functional>
#include <QVariantList>
#include <QVariantMap>

struct mpv_handle;
struct mpv_event;

namespace Video
{
class Player : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Player)
    QML_UNCREATABLE("Use VideoApp.player")
    Q_PROPERTY(QString path READ path NOTIFY fileChanged)                 // local path or web address, "" when nothing
    Q_PROPERTY(bool isWeb READ isWeb NOTIFY fileChanged)
    Q_PROPERTY(QString mediaTitle READ mediaTitle NOTIFY fileChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)
    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY tracksChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool ended READ ended NOTIFY endedChanged)                 // at the end, kept open
    Q_PROPERTY(bool seeking READ seeking NOTIFY seekingChanged)
    Q_PROPERTY(double volume READ volume NOTIFY volumeChanged)            // 0..150
    Q_PROPERTY(bool muted READ muted NOTIFY volumeChanged)
    Q_PROPERTY(double speed READ speed NOTIFY speedChanged)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)   // [{title, time}]
    Q_PROPERTY(int chapter READ chapter NOTIFY chapterChanged)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)   // [{id, title, lang, codec, channels, badge, external, selected}]
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(int aid READ aid NOTIFY tracksChanged)                     // 0 = off
    Q_PROPERTY(int sid READ sid NOTIFY tracksChanged)
    Q_PROPERTY(int secondarySid READ secondarySid NOTIFY tracksChanged)
    Q_PROPERTY(double subDelay READ subDelay NOTIFY subtitleChanged)
    Q_PROPERTY(double subScale READ subScale NOTIFY subtitleChanged)
    Q_PROPERTY(QString subPlace READ subPlace NOTIFY subtitleChanged)      // bottom, higher, top
    Q_PROPERTY(QString subLook READ subLook NOTIFY subtitleChanged)        // plain, yellow, box, outline
    Q_PROPERTY(double audioDelay READ audioDelay NOTIFY audioChanged)
    Q_PROPERTY(bool evenLoudness READ evenLoudness NOTIFY audioChanged)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioChanged)   // [{name, description}]
    Q_PROPERTY(QString audioDevice READ audioDevice NOTIFY audioChanged)
    Q_PROPERTY(double loopA READ loopA NOTIFY loopChanged)                 // -1 when not set
    Q_PROPERTY(double loopB READ loopB NOTIFY loopChanged)
    Q_PROPERTY(int loopTimes READ loopTimes NOTIFY loopChanged)            // 0 = forever
    Q_PROPERTY(int loopsDone READ loopsDone NOTIFY loopChanged)
    Q_PROPERTY(qint64 frameNumber READ frameNumber NOTIFY positionChanged)
    Q_PROPERTY(qint64 frameCount READ frameCount NOTIFY durationChanged)
    Q_PROPERTY(QVariantMap video READ video NOTIFY videoChanged)           // codec, width, height, fps, hwdec, hdr, gamma, pixfmt, dropped, interlaced
    Q_PROPERTY(QVariantMap picture READ picture NOTIFY pictureChanged)     // rotate, flipH, flipV, aspect, zoom, crop, brightness …
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

  public:
    explicit Player(QObject *parent = nullptr);
    ~Player() override;

    mpv_handle *handle() const { return m_mpv; }

    // Which view draws: only that one holds mpv's render context
    QObject *drawer() const { return m_drawer; }
    void setDrawer(QObject *view);
    Q_INVOKABLE void drawIn(QObject *view) { setDrawer(view); }
    // A view has just made its render context: start the video again if it
    // began (or was drawn elsewhere) before there was one to draw it
    Q_INVOKABLE void ensureVideo();
    // The view that draws is about to free its render context (picture in picture
    // and back): the video track is switched off first, and back on by ensureVideo()
    void letGoOfVideo();

    QString path() const { return m_path; }
    bool isWeb() const { return m_web; }
    QString mediaTitle() const { return m_mediaTitle; }
    bool loaded() const { return m_loaded; }
    bool hasVideo() const;
    double duration() const { return m_duration; }
    double position() const { return m_position; }
    bool paused() const { return m_paused; }
    bool ended() const { return m_ended; }
    bool seeking() const { return m_seeking; }
    double volume() const { return m_volume; }
    bool muted() const { return m_muted; }
    double speed() const { return m_speed; }
    QVariantList chapters() const { return m_chapters; }
    int chapter() const { return m_chapter; }
    QVariantList audioTracks() const;
    QVariantList subtitleTracks() const;
    int aid() const { return m_aid; }
    int sid() const { return m_sid; }
    int secondarySid() const { return m_sid2; }
    double subDelay() const { return m_subDelay; }
    double subScale() const { return m_subScale; }
    QString subPlace() const { return m_subPlace; }
    QString subLook() const { return m_subLook; }
    double audioDelay() const { return m_audioDelay; }
    bool evenLoudness() const { return m_evenLoudness; }
    QVariantList audioDevices() const { return m_audioDevices; }
    QString audioDevice() const { return m_audioDevice; }
    double loopA() const { return m_loopA; }
    double loopB() const { return m_loopB; }
    int loopTimes() const { return m_loopTimes; }
    int loopsDone() const { return m_loopsDone; }
    qint64 frameNumber() const { return m_frame; }
    qint64 frameCount() const { return m_frameCount; }
    QVariantMap video() const { return m_video; }
    QVariantMap picture() const { return m_picture; }
    QString error() const { return m_error; }

    // Files
    Q_INVOKABLE bool open(const QString &path, double startAt = 0);       // a local file
    Q_INVOKABLE bool openAddress(const QString &address);                 // http(s), rtsp, …: asked for by the person
    Q_INVOKABLE void stop();

    // Playing
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setPaused(bool on);
    Q_INVOKABLE void seekTo(double seconds, bool exact = true);
    Q_INVOKABLE void seekBy(double seconds);
    Q_INVOKABLE void frameStep(bool forward);
    Q_INVOKABLE void chapterStep(int step);
    Q_INVOKABLE void setVolume(double v);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void setSpeed(double s);

    // Tracks and subtitles
    Q_INVOKABLE void setAudioTrack(int id);
    Q_INVOKABLE void setSubtitleTrack(int id);
    Q_INVOKABLE void setSecondarySubtitle(int id);
    Q_INVOKABLE void cycleSubtitles();
    Q_INVOKABLE bool addSubtitleFile(const QString &path);
    Q_INVOKABLE void setSubDelay(double seconds);
    Q_INVOKABLE void setSubScale(double scale);
    Q_INVOKABLE void setSubPlace(const QString &place);
    Q_INVOKABLE void setSubLook(const QString &look);
    // Room under the subtitles (a share of the picture's height): they rise above the control bar while it shows
    Q_INVOKABLE void setSubRoom(double share);

    // Sound
    Q_INVOKABLE void setAudioDelay(double seconds);
    Q_INVOKABLE void setEvenLoudness(bool on);
    Q_INVOKABLE void setAudioDevice(const QString &name);

    // A–B loop: the first call marks A, the second B, the third clears
    Q_INVOKABLE void markLoop();
    Q_INVOKABLE void setLoop(double a, double b);
    Q_INVOKABLE void clearLoop();
    Q_INVOKABLE void setLoopTimes(int times);

    // Frames and clips
    Q_INVOKABLE QString saveFrame(bool withSubtitles, const QString &folder = QString());   // the PNG's path, "" on failure
    Q_INVOKABLE bool copyFrame(bool withSubtitles);
    Q_INVOKABLE void saveClip(const QString &folder = QString());        // A–B, no re-encoding: clipSaved(path) or clipFailed(why)

    // The picture
    Q_INVOKABLE void setPicture(const QString &key, const QVariant &value);   // rotate, flipH, flipV, aspect, zoom, panX, panY, brightness, contrast, saturation, gamma, deinterlace
    Q_INVOKABLE void setCrop(const QRect &crop);                              // in video pixels; empty: none
    Q_INVOKABLE void resetPicture();

    // For tests: a property straight from mpv
    Q_INVOKABLE QVariant mpvProperty(const QString &name) const;
    Q_INVOKABLE bool command(const QStringList &args);
    // Wait (for tests and screenshots) until a property changes or a time passes, handling mpv's events
    bool waitFor(const std::function<bool()> &done, int timeoutMs);

    static QString picturesFolder();

  signals:
    void fileChanged();
    void loadedChanged();
    void durationChanged();
    void positionChanged();
    void pausedChanged();
    void endedChanged();
    void seekingChanged();
    void volumeChanged();
    void speedChanged();
    void chaptersChanged();
    void chapterChanged();
    void tracksChanged();
    void subtitleChanged();
    void audioChanged();
    void loopChanged();
    void videoChanged();
    void pictureChanged();
    void errorChanged();
    void drawerChanged();
    void fileLoaded();                     // a file has started (tracks known)
    void reachedEnd();                     // played to the end (not looping)
    void seeked();                         // after a seek (MPRIS sends Seeked)
    void clipSaved(const QString &path);
    void clipFailed(const QString &why);

  private slots:
    void handleEvents();

  private:
    void handle(mpv_event *event);
    void setOption(const char *name, const char *value);
    void setString(const char *name, const QString &value);
    void setFlag(const char *name, bool on);
    void setDouble(const char *name, double value);
    void setInt(const char *name, qint64 value);
    QVariant get(const char *name) const;
    void readTracks();
    void readVideo();
    void readAudioDevices();
    void applySubLook();
    void applyFilters();
    void setErrorText(const QString &text);
    void loadFile(const QString &target, bool local, double startAt);

    mpv_handle *m_mpv = nullptr;
    QPointer<QObject> m_drawer;
    int m_heldVideo = 0;     // the video track letGoOfVideo() switched off, for ensureVideo()
    QString m_path, m_mediaTitle, m_error;
    bool m_web = false, m_loaded = false, m_paused = true, m_ended = false, m_seeking = false;
    double m_duration = 0, m_position = 0, m_volume = 100, m_speed = 1;
    bool m_muted = false;
    QVariantList m_chapters;
    int m_chapter = -1;
    QVariantList m_tracks;
    int m_aid = 0, m_sid = 0, m_sid2 = 0;
    double m_subDelay = 0, m_subScale = 1;
    QString m_subPlace = QStringLiteral("bottom"), m_subLook = QStringLiteral("plain");
    double m_audioDelay = 0;
    bool m_evenLoudness = false;
    QVariantList m_audioDevices;
    QString m_audioDevice = QStringLiteral("auto");
    double m_loopA = -1, m_loopB = -1;
    int m_loopTimes = 0, m_loopsDone = 0;
    qint64 m_frame = 0, m_frameCount = 0;
    QVariantMap m_video, m_picture;
    double m_fps = 0;
};
}
