#pragma once
// Shows video frames (the camera, or a recording being played) by painting
// them, for the camera bubble and the trim window. QtMultimedia's own
// VideoOutput needs GPU shaders, and Zirah draws with Qt's software
// renderer on machines without a GPU; painting works with both, and the
// bubble's circle is a plain clip.
//
//   CaptureSession { camera: Camera {}; videoOutput: view.videoSink }
//   MediaPlayer { videoOutput: view.videoSink }
#include <QImage>
#include <QQuickPaintedItem>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtQml/qqmlregistration.h>

class VideoSinkView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVideoSink *videoSink READ videoSink CONSTANT)
    Q_PROPERTY(bool circle READ circle WRITE setCircle NOTIFY looksChanged)    // round, filled (camera bubble)
    Q_PROPERTY(bool mirror READ mirror WRITE setMirror NOTIFY looksChanged)    // as in a mirror (camera)
    Q_PROPERTY(bool crop READ crop WRITE setCrop NOTIFY looksChanged)          // fill and cut, or fit whole
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY frameChanged)
    Q_PROPERTY(QSize frameSize READ frameSize NOTIFY frameChanged)

public:
    explicit VideoSinkView(QQuickItem *parent = nullptr);
    QVideoSink *videoSink() const { return m_sink; }
    bool circle() const { return m_circle; }
    void setCircle(bool on);
    bool mirror() const { return m_mirror; }
    void setMirror(bool on);
    bool crop() const { return m_crop; }
    void setCrop(bool on);
    bool hasFrame() const { return !m_image.isNull(); }
    QSize frameSize() const { return m_image.size(); }
    // Forget the last picture (the player went to another file).
    Q_INVOKABLE void clear();

    void paint(QPainter *painter) override;

protected:
    void updatePolish() override;

signals:
    void looksChanged();
    void frameChanged();

private:
    void take(const QVideoFrame &frame);
    QVideoSink *m_sink;
    QVideoFrame m_frame;     // the newest frame, not yet turned into a picture
    QImage m_image;
    bool m_circle = false, m_mirror = false, m_crop = false;
};
