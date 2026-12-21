#pragma once
// Playing recordings in the app, with libmpv (sound only, no window): play
// and pause, seeking, 15 seconds back and forward, speed from half to twice
// with the pitch kept (mpv's scaletempo2), "skip silences" (FFmpeg's
// silenceremove filter), and jumping between markers.
//
// Files are opened with FFmpeg's "file" protocol only, as in Zirah Video.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <functional>

struct mpv_handle;
struct mpv_event;

namespace Rec
{
class Player : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Player)
    QML_SINGLETON
    Q_PROPERTY(QString path READ path NOTIFY fileChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY fileChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(QString positionText READ positionText NOTIFY positionChanged)   // "5:14.2 / 14:32"
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY speedChanged)       // 0.5 … 2
    Q_PROPERTY(bool skipSilence READ skipSilence WRITE setSkipSilence NOTIFY skipSilenceChanged)
    Q_PROPERTY(QVariantList markers READ markers WRITE setMarkers NOTIFY markersChanged)   // [{name, time}] to jump between
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

  public:
    static Player *instance();
    static Player *create(QQmlEngine *, QJSEngine *);
    ~Player() override;

    QString path() const { return m_path; }
    bool loaded() const { return m_loaded; }
    double duration() const { return m_duration; }
    double position() const { return m_position; }
    QString positionText() const;
    bool playing() const { return m_playing && m_loaded; }
    double speed() const { return m_speed; }
    void setSpeed(double s);
    bool skipSilence() const { return m_skip; }
    void setSkipSilence(bool on);
    QVariantList markers() const { return m_markers; }
    void setMarkers(const QVariantList &m);
    QString error() const { return m_error; }

    // Opens (paused unless play), at a time
    Q_INVOKABLE bool open(const QString &path, bool play = false, double at = 0);
    Q_INVOKABLE void close();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void skip(double seconds);          // ±15
    Q_INVOKABLE void nextMarker();
    Q_INVOKABLE void previousMarker();
    Q_INVOKABLE void jumpToMarker(int index);

    // Tests: handle mpv's events until done() or the time is up
    bool waitFor(const std::function<bool()> &done, int timeoutMs);
    // Screenshots: a made-up position
    void setDemo(const QString &path, double position, double duration);

  signals:
    void fileChanged();
    void durationChanged();
    void positionChanged();
    void playingChanged();
    void speedChanged();
    void skipSilenceChanged();
    void markersChanged();
    void errorChanged();
    void ended();

  private slots:
    void handleEvents();

  private:
    explicit Player(QObject *parent = nullptr);
    void handle(mpv_event *e);
    void command(const QList<QByteArray> &args);
    void setFlag(const char *name, bool on);
    void applyFilter();
    void setError(const QString &e);

    mpv_handle *m_mpv = nullptr;
    QString m_path, m_error;
    bool m_loaded = false, m_playing = false, m_skip = false, m_demo = false;
    double m_duration = 0, m_position = 0, m_speed = 1;
    QVariantList m_markers;
};
}
