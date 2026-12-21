#pragma once
// The recording's sound: the microphone and the sound from apps, each read
// from PipeWire by pw-record (raw 48 kHz stereo), placed on the recording's
// timeline and sent to the encoder as two tracks in 20 ms blocks. The
// encoder mixes them for the file and keeps each on its own for the trim
// window (ffmpegargs.h).
//
// The mixer, not ffmpeg, reads the sound, so that pausing and switching a
// source off mid-recording need no new ffmpeg: a source that is off simply
// sends silence, and its pw-record is stopped (the microphone is really let
// go, and the top bar's microphone light goes out). Lives in its own thread.
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QTimer>

namespace rec {

class Encoder;
class Timeline;

class AudioMixer : public QObject
{
    Q_OBJECT

public:
    enum Source { Mic = 0, App = 1 };   // encoder tracks 2 and 3
    static constexpr int kRate = 48000;
    static constexpr int kChannels = 2;

    // testTones: steady tones instead of PipeWire (tests, ZIRAH_RECORDER_TEST).
    AudioMixer(Timeline *timeline, bool testTones, QObject *parent = nullptr);
    ~AudioMixer() override;

    // Run these in the mixer's thread (queued or blocking-queued calls).
    Q_INVOKABLE void begin(QObject *encoder, bool mic, bool app);
    Q_INVOKABLE void setSource(int which, bool on);
    // Writes the sound up to the pause and lets the sources go.
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    // Writes what is left and stops; nothing more goes to the encoder.
    Q_INVOKABLE void end();

signals:
    void level(double micLevel);                    // 0…1, a few times a second
    void sourceFailed(int which, const QString &why);
    void sourceUsed(int which);                     // the source delivered sound

private:
    struct Input {
        QProcess *process = nullptr;
        QTimer *tone = nullptr;          // test tone instead of a process
        QElapsedTimer toneClock;
        qint64 toneFrames = 0;
        bool on = false;
        bool used = false;
        bool anchored = false;           // startIndex is known
        qint64 startIndex = 0;           // timeline sample index of the fifo's first frame
        QByteArray fifo;                 // whole frames, interleaved s16
        QByteArray partial;              // bytes of an incomplete frame
    };
    void startInput(int which);
    void stopInput(int which);
    void take(int which, QByteArray data);
    void makeTone(int which);
    void tick();
    void produce(qint64 untilIndex);
    qint64 nowIndex() const;

    Timeline *m_timeline;
    bool m_testTones;
    Encoder *m_encoder = nullptr;
    Input m_in[2];
    QTimer m_tick;
    qint64 m_out = 0;                    // next sample index to write
    bool m_paused = false;
    double m_level = 0;
    QElapsedTimer m_levelClock;
};

}
