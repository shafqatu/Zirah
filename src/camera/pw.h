#pragma once
// Zirah Camera's side of PipeWire (libpipewire, one pw_thread_loop):
//
//   - the cameras and microphones PipeWire offers (its registry: nodes of
//     class Video/Source and Audio/Source), each camera by its node.name, a
//     plain name, where it is (front, back, USB) and whether it's an
//     infrared one (listed, never used);
//   - the picture: one capture stream from the chosen camera, raw video in
//     any of the common formats or MJPG, at most 1920×1080, turned into
//     RGB pictures (FFmpeg's swscale, its MJPG decoder) on PipeWire's thread.
//     The newest picture is kept; frameArrived() says one came (at most one
//     waits in the GUI thread's queue). A frame sink sees every picture on
//     PipeWire's thread (the film).
//   - the sound for films: a capture stream from a microphone, 48 kHz
//     float stereo, with its level for the meter.
//
// The streams are named for the top bar's light: application.name "Zirah
// Camera", media.role Camera. Zirah Camera never opens /dev/video* itself:
// PipeWire (and through it libcamera, for laptop cameras) does.
#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

namespace Cam
{
struct CameraInfo
{
    QString name;          // node.name: how it is asked for
    QString label;         // node.description
    QString place;         // "front", "back", "usb", "" (unknown)
    QString api;           // "v4l2", "libcamera"
    bool infrared = false; // Windows Hello's: listed, never used
    QString path;          // /dev/video0 (v4l2), for the details
};

class Pw : public QObject
{
    Q_OBJECT

  public:
    using FrameSink = std::function<void(const QImage &picture, qint64 usec)>;
    using SoundSink = std::function<void(const float *samples, int frames)>;   // stereo, interleaved

    static Pw *instance();
    ~Pw() override;

    // Connect (on first use); false when PipeWire isn't running
    bool connect();
    bool connected() const { return m_connected; }

    QList<CameraInfo> cameras() const;
    QVariantList microphones() const;   // [{name, label}]

    // The picture: from the camera named (node.name); "" stops it
    void watch(const QString &camera);
    QString watching() const { return m_watching; }
    bool flowing() const { return m_flowing; }
    QImage latest() const;
    QSize frameSize() const;
    // Every picture, on PipeWire's thread (null stops)
    void setFrameSink(FrameSink sink);

    // The sound: from the microphone named ("" = the default one); stop with soundOff()
    bool soundOn(const QString &microphone, SoundSink sink);
    void soundOff();
    // The microphone's level, 0..1, for the meter (the last 50 ms)
    float level() const { return m_level.load(); }

  signals:
    void devicesChanged();
    void frameArrived();
    void flowingChanged();
    // The camera went away, or PipeWire said no (a door's answer, the driver off)
    void streamError(const QString &why);

  public:
    struct Impl;

  private:
    Pw();
    std::unique_ptr<Impl> d;
    bool m_connected = false;
    QString m_watching;
    bool m_flowing = false;
    std::atomic<float> m_level{0.0f};
    friend struct Impl;
};
}
