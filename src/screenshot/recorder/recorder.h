#pragma once
// Screen recording (the canvas board "ScreenshotRecord", step Recording).
//
// Recorder is the QML singleton the app drives: start() with what to record,
// then pause/resume/stop, while the recording bar (RecorderUi.qml) shows the
// time and the sound. Pictures come from the frame thread (framepump.h),
// sound from the mixer thread (audiomixer.h); both go to ffmpeg through the
// encoder (encoder.h). Files go to ~/Videos/Screen recordings; finished()
// hands the file to the trim window.
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QRect>
#include <QSize>
#include <QThread>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "framepump.h"
#include "timeline.h"

class QQmlEngine;
class QJSEngine;

namespace rec { class Encoder; class AudioMixer; }

class Recorder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool recording READ recording NOTIFY stateChanged)      // started and not yet stopped
    Q_PROPERTY(bool starting READ starting NOTIFY stateChanged)        // start() called, no picture yet
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)            // by the person, or while the session is locked
    Q_PROPERTY(bool locked READ locked NOTIFY stateChanged)            // paused because the screen is locked
    Q_PROPERTY(bool finishing READ finishing NOTIFY stateChanged)      // stopped; the file is being written
    Q_PROPERTY(double elapsed READ elapsed NOTIFY elapsedChanged)      // seconds recorded, pauses left out
    Q_PROPERTY(QString lastFile READ lastFile NOTIFY lastFileChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)           // why the last start or recording failed
    // What is being recorded
    Q_PROPERTY(QString kind READ kind NOTIFY stateChanged)             // area | output | view
    Q_PROPERTY(QRect area READ area NOTIFY stateChanged)               // global logical
    Q_PROPERTY(QString outputName READ outputName NOTIFY stateChanged) // the screen it is on
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY stateChanged)     // the file's picture, in pixels
    Q_PROPERTY(int fps READ fps NOTIFY stateChanged)
    Q_PROPERTY(QString format READ format NOTIFY stateChanged)         // mp4 | webm
    // Sound, switchable while recording (the bar's buttons)
    Q_PROPERTY(bool microphone READ microphone WRITE setMicrophone NOTIFY soundChanged)
    Q_PROPERTY(bool appSound READ appSound WRITE setAppSound NOTIFY soundChanged)
    Q_PROPERTY(double micLevel READ micLevel NOTIFY micLevelChanged)   // 0…1
    Q_PROPERTY(QString soundProblem READ soundProblem NOTIFY soundChanged)
    Q_PROPERTY(int droppedFrames READ droppedFrames NOTIFY elapsedChanged)
    Q_PROPERTY(QString folder READ folder CONSTANT)

public:
    static Recorder *instance();
    static Recorder *create(QQmlEngine *, QJSEngine *);
    ~Recorder() override;

    // what = { kind: "area"|"output"|"view", rect: {x, y, w|width, h|height}
    //          (global logical; for a view, where it is now), output: name,
    //          viewId: n }, and optionally format, fps, microphone, appSound
    // to override the settings (~/.config/zirah/screenshot.json).
    Q_INVOKABLE void start(const QVariantMap &what);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void togglePause();

    bool recording() const { return m_state == Starting || m_state == Recording; }
    bool starting() const { return m_state == Starting; }
    bool paused() const { return m_state == Recording && (m_userPaused || m_locked); }
    bool locked() const { return m_locked; }
    bool finishing() const { return m_state == Finishing; }
    double elapsed() const { return m_elapsed; }
    QString lastFile() const { return m_lastFile; }
    QString error() const { return m_error; }
    QString kind() const { return m_target.kind; }
    QRect area() const { return m_target.rect; }
    QString outputName() const { return m_target.output; }
    QSize frameSize() const { return m_frameSize; }
    int fps() const { return m_fps; }
    QString format() const { return m_format; }
    bool microphone() const { return m_mic; }
    void setMicrophone(bool on);
    bool appSound() const { return m_app; }
    void setAppSound(bool on);
    double micLevel() const { return m_micLevel; }
    QString soundProblem() const { return m_soundProblem; }
    int droppedFrames() const;
    QString folder() const { return recordingsFolder(); }

    // ~/Videos/Screen recordings
    static QString recordingsFolder();
    // What the trim window can do with a recording's sound:
    // {mic: recorded, app: recorded, stems: path of the separate tracks or ""}
    static QVariantMap soundInfo(const QString &recording);
    // Forget the separate tracks kept for a recording (after Save or Delete).
    static void dropStems(const QString &recording);

signals:
    void stateChanged();
    void elapsedChanged();
    void lastFileChanged();
    void errorChanged();
    void soundChanged();
    void micLevelChanged();
    void started();
    void finished(const QString &path);
    void failed(const QString &message);

private:
    explicit Recorder(QObject *parent = nullptr);
    enum State { Idle, Starting, Recording, Finishing };
    void onReady(QSize size);
    void onPumpFailed(const QString &why);
    void onLocked(bool locked);
    void onEncoderFinished(bool ok, const QString &error);
    void applyPause();
    void stopThreads();
    void shutdown();
    void finalize(bool encoderOk, const QString &encoderError);
    void done(const QString &path);
    void fail(const QString &message);
    void setState(State s);
    void tidyLeftovers();
    QString message(const QString &captureError) const;

    State m_state = Idle;
    rec::Target m_target;
    QString m_format = QStringLiteral("mp4");
    int m_fps = 30;
    bool m_mic = true, m_app = true;
    bool m_micUsed = false, m_appUsed = false;
    bool m_userPaused = false, m_locked = false;
    int m_test = 0;
    bool m_quitting = false;
    QSize m_frameSize;
    double m_elapsed = 0;
    double m_micLevel = 0;
    QString m_soundProblem;
    QString m_lastFile, m_error;
    QString m_name, m_partial, m_final, m_stems;
    QString m_stopNote;            // why the recording stopped by itself, if it did
    rec::Timeline m_timeline;
    rec::FramePump *m_pump = nullptr;
    rec::Encoder *m_encoder = nullptr;
    rec::AudioMixer *m_mixer = nullptr;
    QThread *m_audioThread = nullptr;
    QProcess *m_remux = nullptr;
    QTimer m_clock;
    int m_lastDropped = 0;
};
