#pragma once
// Where frames come from. The real program reads the screen through the
// zirah-capture client (capturegrabber.cpp); the tests draw a moving pattern.
// A grabber lives in one thread: the factory is called in the thread that
// will use it, because the capture client has one Wayland queue per thread.
#include <QImage>
#include <QRect>
#include <QString>
#include <functional>
#include <memory>

namespace portal
{
struct Target
{
    enum Kind { None, Output, View, Region };
    Kind kind = None;
    QString output;         // Output: QScreen::name()
    quint32 viewId = 0;     // View: Wayfire's view id
    QRect region;           // Region: global logical coordinates
};

struct Grab
{
    // What went wrong, by what the caller should do about it
    enum Fail { None, Locked, Gone, Busy, Other };
    QImage image;           // ARGB32_Premultiplied
    qreal scale = 1;
    QRect logical;          // where the picture lies, global logical coordinates
    Fail fail = None;
    QString error;
    bool ok() const { return fail == None && !image.isNull(); }
};

class Grabber
{
  public:
    virtual ~Grabber() = default;
    virtual bool available() const = 0;
    virtual void setLabel(const QString &label) = 0;
    // flags: ZirahCapture's Cursor = 1, Shadow = 2, Stream = 4
    virtual Grab grab(const Target &target, int flags) = 0;
};

using GrabberFactory = std::function<std::unique_ptr<Grabber>()>;

enum GrabFlag { GrabCursor = 1, GrabShadow = 2, GrabStream = 4 };
}
