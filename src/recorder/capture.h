#pragma once
// Taking sound from PipeWire (libpipewire: a pw_thread_loop with one or two
// capture pw_streams, 32-bit float at 48 kHz).
//
// Sources: any PipeWire source (a microphone, line-in, a USB interface),
// "sound this computer plays" (the default output's monitor,
// stream.capture.sink), or a microphone and the computer's sound together,
// each with its own gain. With two, the microphone leads: each time it
// brings sound, the same amount is taken from the computer's (a little
// queue absorbs their timing differences) and the two are added.
//
// The streams are named for the shell's microphone light: application.name
// "Zirah Recorder", node.name zirah-recorder (zirah-recorder-sound for
// the computer's sound), media.role Production. Pausing makes them inactive
// (pw_stream_set_active), so the microphone isn't listened to and the light
// goes out; the file simply goes on where it stopped.
//
// A chosen source is targeted by name and not moved elsewhere
// (node.dont-reconnect): when it goes away (a USB microphone pulled out),
// lost() says so and the recorder keeps what it has.
//
// "Listen in headphones" plays the mix back through a playback stream
// (zirah-recorder-monitor) with a fifth of a second of slack.
#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace Rec
{
struct CaptureInput
{
    QString target;        // node.name of the source, or of the output whose sound is taken; "" = the default
    bool monitor = false;  // the output's sound (stream.capture.sink)
    float gain = 1.0f;     // linear
};

class Capture : public QObject
{
    Q_OBJECT

  public:
    // Called on PipeWire's thread with the (mixed) samples, interleaved
    using Sink = std::function<void(const float *samples, int frames)>;

    explicit Capture(QObject *parent = nullptr);
    ~Capture() override;

    // One or two inputs (the first leads); channels 1 or 2
    bool start(const QList<CaptureInput> &inputs, int channels, Sink sink, QString *error);
    void setActive(bool on);      // pause / resume
    void setGain(int input, float gain);
    // Hear what is recorded (in headphones): a playback stream fed with the mix
    void setMonitor(bool on);
    void stop();                  // after it returns, the sink isn't called again
    bool running() const;
    // Whether PipeWire answers at all
    static bool available();

  signals:
    // A source went away or PipeWire stopped; queued to the object's thread
    void lost(const QString &why);
    // The first sound arrived
    void flowing();

  public:
    struct Impl;   // PipeWire's side (capture.cpp)

  private:
    std::unique_ptr<Impl> d;
};
}
