#include "videosinkview.h"

#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>

VideoSinkView::VideoSinkView(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_sink(new QVideoSink(this))
{
    setAntialiasing(true);
    // Frames arrive from the media thread; take them in the item's thread.
    connect(m_sink, &QVideoSink::videoFrameChanged, this, &VideoSinkView::take, Qt::QueuedConnection);
}

void VideoSinkView::setCircle(bool on) { if (m_circle != on) { m_circle = on; emit looksChanged(); update(); } }
void VideoSinkView::setMirror(bool on) { if (m_mirror != on) { m_mirror = on; emit looksChanged(); update(); } }
void VideoSinkView::setCrop(bool on) { if (m_crop != on) { m_crop = on; emit looksChanged(); update(); } }

void VideoSinkView::clear()
{
    const bool had = !m_image.isNull();
    m_frame = QVideoFrame();
    m_image = QImage();
    if (had) emit frameChanged();
    update();
}

void VideoSinkView::take(const QVideoFrame &frame)
{
    // Only the newest frame is kept, as it came; it becomes a picture once, before the
    // view is next drawn. Turned into one here, every frame cost a conversion and a
    // smooth scaling in the window's thread, frames that would never be seen too: once
    // that thread fell behind (drawing without a GPU, as in QEMU, it is busy all the
    // time with one camera) each frame waited its turn in the queue, and the queue grew
    // for as long as the camera ran.
    if (!frame.isValid()) return;
    m_frame = frame;
    polish();
}

void VideoSinkView::updatePolish()
{
    if (!m_frame.isValid()) return;
    // Scaled down here, once, so painting stays cheap (a 4K frame into a
    // small preview), keeping enough pixels for a sharp picture.
    QImage img = m_frame.toImage();
    m_frame = QVideoFrame();
    if (img.isNull()) return;
    const QSize room = (QSizeF(width(), height()) * (window() ? window()->devicePixelRatio() : 1.0)).toSize();
    if (room.width() > 0 && room.height() > 0 && (img.width() > room.width() * 1.5 || img.height() > room.height() * 1.5))
        img = img.scaled(room, m_crop || m_circle ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const bool sizeChanged = img.size() != m_image.size() || m_image.isNull();
    m_image = img;
    if (sizeChanged) emit frameChanged();
    update();
}

void VideoSinkView::paint(QPainter *p)
{
    if (m_image.isNull()) return;
    const QRectF box(0, 0, width(), height());
    QSizeF s = m_image.size();
    s.scale(box.size(), m_crop || m_circle ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
    const QRectF target(box.center().x() - s.width() / 2, box.center().y() - s.height() / 2, s.width(), s.height());
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->setRenderHint(QPainter::Antialiasing);
    if (m_circle) {
        QPainterPath round;
        round.addEllipse(box);
        p->setClipPath(round);
    } else {
        p->setClipRect(box);
    }
    if (m_mirror) {
        p->translate(width(), 0);
        p->scale(-1, 1);
    }
    p->drawImage(target, m_image);
}
