#pragma once
// The mpv core behind Zirah Audio: sound only (no video, no cover shown as
// video), gapless between songs (mpv's own playlist is the queue, with the
// next song opened before this one ends), ReplayGain, a 10-band equalizer,
// speed that keeps the pitch, the output, and the sleep timer's fade.
// Everything QML shows is a property here, kept up to date from mpv's
// property observers.
//
// Safety, as in Zirah Video: FFmpeg gets only local protocols and
// references inside files (playlists, EDL) aren't followed, so nothing in a
// file can make the player go online.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

struct mpv_handle;
struct mpv_event;

namespace Audio
{
class Player : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Player)
    QML_UNCREATABLE("Use AudioApp.player")
    Q_PROPERTY(QString path READ path NOTIFY fileChanged)                 // the song playing ("" when none)
    Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY pausedChanged)            // loaded, not paused, not at the end
    Q_PROPERTY(bool ended READ ended NOTIFY endedChanged)                 // the queue played to its end
    Q_PROPERTY(double position READ position NOTIFY positionChanged)      // seconds
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(double volume READ volume NOTIFY volumeChanged)            // 0..100
    Q_PROPERTY(bool muted READ muted NOTIFY volumeChanged)
    Q_PROPERTY(double speed READ speed NOTIFY speedChanged)               // 0.5..2, the pitch kept
    Q_PROPERTY(QString replayGain READ replayGain NOTIFY soundChanged)    // off, track, album
    Q_PROPERTY(double preamp READ preamp NOTIFY soundChanged)             // dB added to ReplayGain, -15..15
    Q_PROPERTY(bool eqEnabled READ eqEnabled NOTIFY eqChanged)            // off: the bands stay, nothing is applied
    Q_PROPERTY(QString eqPreset READ eqPreset NOTIFY eqChanged)           // Flat, Bass, Treble, Voice, Loudness, Custom
    Q_PROPERTY(QVariantList eqBands READ eqBands NOTIFY eqChanged)        // 10 gains in dB, -12..12
    Q_PROPERTY(QVariantList eqFrequencies READ eqFrequencies CONSTANT)    // 31 … 16000 Hz
    Q_PROPERTY(QStringList eqPresets READ eqPresets CONSTANT)
    Q_PROPERTY(QString eqFilter READ eqFilter NOTIFY eqChanged)           // mpv's "af" for it ("" when flat)
    Q_PROPERTY(QVariantList eqCurve READ eqCurve NOTIFY eqChanged)        // [{f, db}] × 64, for drawing the curve
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)   // [{name, description, kind}] kind: computer, speakers,
                                                                          // headphones, bluetooth, hdmi, usb
    Q_PROPERTY(QString device READ device NOTIFY devicesChanged)          // "auto" = the computer's own choice
    Q_PROPERTY(QVariantMap format READ format NOTIFY formatChanged)       // {codec, rate, channels, bitrate} of what plays
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

  public:
    explicit Player(QObject *parent = nullptr);
    ~Player() override;

    QString path() const { return m_path; }
    bool loaded() const { return m_loaded; }
    bool paused() const { return m_paused; }
    bool playing() const { return m_loaded && !m_paused && !m_ended; }
    bool ended() const { return m_ended; }
    double position() const { return m_position; }
    double duration() const { return m_duration; }
    double volume() const { return m_volume; }
    bool muted() const { return m_muted; }
    double speed() const { return m_speed; }
    QString replayGain() const { return m_replayGain; }
    double preamp() const { return m_preamp; }
    bool eqEnabled() const { return m_eqEnabled; }
    QString eqPreset() const { return m_eqPreset; }
    QVariantList eqBands() const;
    QVariantList eqFrequencies() const;
    QStringList eqPresets() const;
    QString eqFilter() const { return m_eqEnabled ? filterFor(m_bands) : QString(); }
    QVariantList eqCurve() const;
    QVariantList devices() const { return m_devices; }
    QString device() const { return m_device; }
    QVariantMap format() const { return m_format; }
    QString error() const { return m_error; }

    // ---- playing ----
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setPaused(bool on);
    Q_INVOKABLE void seekTo(double seconds);
    Q_INVOKABLE void seekBy(double seconds);
    Q_INVOKABLE void setVolume(double v);
    Q_INVOKABLE void setMuted(bool on);
    Q_INVOKABLE void toggleMute() { setMuted(!m_muted); }
    Q_INVOKABLE void setSpeed(double s);

    // ---- sound ----
    Q_INVOKABLE void setReplayGain(const QString &mode);
    Q_INVOKABLE void setPreamp(double db);
    Q_INVOKABLE void setEqEnabled(bool on);
    Q_INVOKABLE void setEqPreset(const QString &name);
    Q_INVOKABLE void setEqBand(int band, double db);       // makes the preset Custom
    Q_INVOKABLE void setEqBands(const QVariantList &bands);
    /** The bands a preset has (Custom: the person's own) */
    Q_INVOKABLE QVariantList presetBands(const QString &name) const;
    void setCustomBands(const QVariantList &bands);         // from the settings
    Q_INVOKABLE void setDevice(const QString &name);

    // ---- mpv's playlist, the queue underneath ----
    QVariantList playlist() const { return m_playlist; }   // [{filename, id, current, playing}]
    int playlistPos() const { return m_playlistPos; }
    /** Replaces the list and starts `start` (at `startAt` s), paused if asked */
    void loadList(const QStringList &paths, int start, double startAt, bool paused);
    void appendFiles(const QStringList &paths);
    void insertFiles(int at, const QStringList &paths);
    void moveEntry(int from, int to);                       // `to`: its index afterwards
    void removeEntry(int index);
    void clearList();
    void playIndex(int index);
    void next();
    void previous();                                        // the song's start first, after 3 s
    void setLoop(const QString &repeat);                    // off, all, one
    /** --screenshot: outputs as the design shows them */
    void setDemoDevices(const QVariantList &devices, const QString &chosen);
    /** The sleep timer's fade: the volume × factor, not saved */
    void setFade(double factor);
    double fade() const { return m_fade; }

    // For tests: a property straight from mpv, a command, and waiting for something to happen
    Q_INVOKABLE QVariant mpvProperty(const QString &name) const;
    Q_INVOKABLE bool command(const QStringList &args);
    bool waitFor(const std::function<bool()> &done, int timeoutMs);

    /** mpv's "af" for these 10 gains: equalizer filters with room taken off first, so nothing clips */
    static QString filterFor(const QList<double> &bands);
    /** The bands' combined response in dB at f Hz */
    static double response(const QList<double> &bands, double f);
    static const QList<double> &frequencies();

  signals:
    void fileChanged();
    void loadedChanged();
    void pausedChanged();
    void endedChanged();
    void positionChanged();
    void durationChanged();
    void volumeChanged();
    void speedChanged();
    void soundChanged();
    void eqChanged();
    void devicesChanged();
    void formatChanged();
    void errorChanged();
    void playlistChanged();
    void fileLoaded();                                  // a song has started (its length known)
    void entryStarted(qint64 entryId);
    void entryEnded(qint64 entryId, bool reachedEnd);   // reachedEnd: played to its end (not skipped or stopped)
    void seeked();

  private slots:
    void handleEvents();

  private:
    void handle(mpv_event *event);
    void setOption(const char *name, const char *value);
    void setString(const char *name, const QString &value);
    void setFlag(const char *name, bool on);
    void setDouble(const char *name, double value);
    QVariant get(const char *name) const;
    void readPlaylist();
    void readDevices();
    void readFormat();
    void applyVolume();
    void applyEq();
    void setErrorText(const QString &text);

    mpv_handle *m_mpv = nullptr;
    QString m_path, m_error;
    bool m_loaded = false, m_paused = true, m_ended = false, m_muted = false;
    double m_position = 0, m_duration = 0, m_volume = 80, m_speed = 1, m_fade = 1;
    QString m_replayGain = QStringLiteral("album");
    double m_preamp = 0;
    QString m_eqPreset = QStringLiteral("Flat");
    bool m_eqEnabled = true;
    QList<double> m_bands, m_custom;
    QVariantList m_devices;
    QString m_device = QStringLiteral("auto");
    QVariantMap m_format;
    QVariantList m_playlist;
    int m_playlistPos = -1;
    double m_pendingStart = 0;
    bool m_demoDevices = false;
};
}
