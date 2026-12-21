#pragma once
// The frame thread: takes pictures of what is being recorded, as often as
// the frame rate asks, and hands each to the encoder with its moment on the
// recording's timeline. A capture blocks for about a frame, so it runs in a
// thread of its own with its own capture client (the library wants one
// client per thread).
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QRect>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace rec {

class Encoder;
class Timeline;

// What is recorded, as the app asked for it.
struct Target {
    QString kind;        // "area" | "output" | "view"
    QRect rect;          // global logical (area; for the others where it is on screen)
    QString output;      // QScreen::name()
    quint32 viewId = 0;
    bool clicks = false; // a ring where the pointer clicks (the capture plugin draws it)
};

struct Grab {
    QImage image;
    QString error;       // "" when it worked; else the capture library's word ("locked", "gone"…)
};

class FrameSource
{
public:
    virtual ~FrameSource() = default;
    virtual QString open() = 0;      // "" when it can capture, else why not
    virtual Grab grab() = 0;
};

// The screen, through the zirah-capture plugin (pointer drawn, counted as a
// stream labelled "Recording" for the shell's light). Null when the app was
// built without the capture library.
std::unique_ptr<FrameSource> captureSource(const Target &target);
// A moving test picture, paced like a 60 Hz screen (tests, ZIRAH_RECORDER_TEST).
std::unique_ptr<FrameSource> patternSource(QSize size);

class FramePump : public QObject
{
    Q_OBJECT

public:
    using Factory = std::function<std::unique_ptr<FrameSource>()>;
    FramePump(Factory factory, int fps, Timeline *timeline, QObject *parent = nullptr);
    ~FramePump() override;

    // Opens the source in the thread and takes a first picture: ready(size)
    // with the size the file will have, or failed(why).
    void start();
    // From now on frames go to `encoder` (null: nowhere). Any thread.
    void attach(Encoder *encoder);
    void stop();

signals:
    void ready(QSize size);
    void failed(const QString &error);
    // The session was locked (captures refused) or unlocked again.
    void lockedChanged(bool locked);

private:
    void run();
    QImage fit(const QImage &image) const;

    Factory m_factory;
    int m_fps;
    Timeline *m_timeline;
    QSize m_size;
    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    QMutex m_mutex;
    Encoder *m_encoder = nullptr;
};

}
