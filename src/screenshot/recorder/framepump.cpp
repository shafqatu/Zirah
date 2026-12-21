#include "framepump.h"
#include "encoder.h"
#include "timeline.h"

#include <QPainter>
#include <chrono>
#include <cmath>

// Set by files.cmake when the capture client library is linked
#ifdef ZIRAH_RECORDER_HAVE_CAPTURE
#include "capture.h"
#endif

namespace rec {
namespace {

using Clock = std::chrono::steady_clock;

// Errors after which this recording can't go on.
bool fatal(const QString &error)
{
    return error == QLatin1String("unavailable") || error == QLatin1String("gone")
        || error == QLatin1String("invalid") || error == QLatin1String("connection");
}

#ifdef ZIRAH_RECORDER_HAVE_CAPTURE
class CaptureSource : public FrameSource
{
public:
    explicit CaptureSource(const Target &t) : m_target(t) {}
    QString open() override
    {
        m_client = std::make_unique<ZirahCapture::Client>();
        if (!m_client->available()) return QStringLiteral("unavailable");
        // The shell's red light reads this while the stream runs.
        m_client->setLabel(QStringLiteral("Recording"));
        return {};
    }
    Grab grab() override
    {
        const int flags = ZirahCapture::Cursor | ZirahCapture::Stream | (m_target.clicks ? ZirahCapture::Clicks : 0);
        ZirahCapture::Shot shot;
        if (m_target.kind == QLatin1String("output")) shot = m_client->captureOutput(m_target.output, flags);
        else if (m_target.kind == QLatin1String("view")) shot = m_client->captureView(m_target.viewId, flags);
        else shot = m_client->captureRegion(m_target.rect, flags);
        if (shot.ok()) return {shot.image, {}};
        return {{}, shot.error.isEmpty() ? QStringLiteral("invalid") : shot.error};
    }

private:
    Target m_target;
    std::unique_ptr<ZirahCapture::Client> m_client;
};
#endif

class PatternSource : public FrameSource
{
public:
    explicit PatternSource(QSize size) : m_size(size), m_start(Clock::now()), m_next(m_start) {}
    QString open() override { return {}; }
    Grab grab() override
    {
        // Wait for the next "vblank", as a real capture does.
        m_next += std::chrono::microseconds(16667);
        const auto now = Clock::now();
        if (m_next > now) std::this_thread::sleep_until(m_next);
        else m_next = now;
        const double t = std::chrono::duration<double>(Clock::now() - m_start).count();
        QImage img(m_size, QImage::Format_ARGB32_Premultiplied);
        QPainter p(&img);
        QLinearGradient g(0, 0, m_size.width(), m_size.height());
        g.setColorAt(0, QColor("#1E3A8A"));
        g.setColorAt(1, QColor("#0EA5E9"));
        p.fillRect(img.rect(), g);
        // A square that crosses the picture every two seconds, and one
        // stripe per elapsed second: dropped frames show as jumps.
        const int side = m_size.height() / 4;
        const double x = std::fmod(t / 2.0, 1.0) * (m_size.width() - side);
        p.fillRect(QRectF(x, (m_size.height() - side) / 2.0, side, side), QColor("#F59E0B"));
        for (int s = 0; s < int(t) && s < 60; ++s)
            p.fillRect(QRectF(8 + s * 10, 8, 6, 20), Qt::white);
        return {img, {}};
    }

private:
    QSize m_size;
    Clock::time_point m_start, m_next;
};

}

std::unique_ptr<FrameSource> captureSource(const Target &target)
{
#ifdef ZIRAH_RECORDER_HAVE_CAPTURE
    return std::make_unique<CaptureSource>(target);
#else
    Q_UNUSED(target);
    return nullptr;
#endif
}

std::unique_ptr<FrameSource> patternSource(QSize size)
{
    return std::make_unique<PatternSource>(size);
}

FramePump::FramePump(Factory factory, int fps, Timeline *timeline, QObject *parent)
    : QObject(parent), m_factory(std::move(factory)), m_fps(qBound(1, fps, 120)), m_timeline(timeline)
{
}

FramePump::~FramePump()
{
    stop();
}

void FramePump::start()
{
    if (m_thread.joinable()) return;
    m_stop = false;
    m_thread = std::thread([this] { run(); });
}

void FramePump::attach(Encoder *encoder)
{
    QMutexLocker lock(&m_mutex);
    m_encoder = encoder;
}

void FramePump::stop()
{
    m_stop = true;
    if (m_thread.joinable()) m_thread.join();
    attach(nullptr);
}

QImage FramePump::fit(const QImage &image) const
{
    // A window that changed size, or moved to a screen of another scale: the
    // file keeps its first size, the picture is fitted into it.
    if (image.size() == m_size) return image;
    QImage out(m_size, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::black);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QSize s = image.size().scaled(m_size, Qt::KeepAspectRatio);
    p.drawImage(QRect(QPoint((m_size.width() - s.width()) / 2, (m_size.height() - s.height()) / 2), s), image);
    return out;
}

void FramePump::run()
{
    std::unique_ptr<FrameSource> source = m_factory ? m_factory() : nullptr;
    if (!source) {
        emit failed(QStringLiteral("unavailable"));
        return;
    }
    const QString why = source->open();
    if (!why.isEmpty()) {
        emit failed(why);
        return;
    }

    // The first picture sets the file's size. A busy compositor gets a few tries.
    Grab first;
    for (int i = 0; i < 20 && !m_stop; ++i) {
        first = source->grab();
        if (first.error.isEmpty() || fatal(first.error) || first.error == QLatin1String("locked")) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (m_stop) return;
    if (!first.error.isEmpty() || first.image.isNull()) {
        emit failed(first.error.isEmpty() ? QStringLiteral("invalid") : first.error);
        return;
    }
    m_size = first.image.size();
    emit ready(m_size);

    const auto period = std::chrono::microseconds(1000000 / m_fps);
    auto next = Clock::now();
    bool locked = false;
    while (!m_stop) {
        if (m_timeline->paused() && !locked) {
            // Paused: nothing is recorded, but a picture every 1.5 s keeps
            // the shell's light (it lists streams seen in the last 2 s) and
            // its Stop button there until the recording really ends.
            const auto wake = Clock::now() + std::chrono::milliseconds(1500);
            while (!m_stop && m_timeline->paused() && Clock::now() < wake)
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
            if (!m_stop && m_timeline->paused()) {
                const Grab g = source->grab();
                if (fatal(g.error)) {
                    emit failed(g.error);
                    return;
                }
            }
            next = Clock::now();
            continue;
        }
        Grab g = source->grab();
        if (!g.error.isEmpty()) {
            if (fatal(g.error)) {
                emit failed(g.error);
                return;
            }
            if (g.error == QLatin1String("locked")) {
                if (!locked) { locked = true; emit lockedChanged(true); }
                // Look again now and then for the session to come back.
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            } else {
                std::this_thread::sleep_for(period);
            }
            next = Clock::now();
            continue;
        }
        if (locked) {
            locked = false;
            emit lockedChanged(false);
        }
        const qint64 ts = m_timeline->nowUs();
        if (!m_timeline->paused()) {
            const QImage frame = fit(g.image);
            QMutexLocker lock(&m_mutex);
            if (m_encoder) m_encoder->pushVideo(frame, ts / 1000);
        }
        // Keep the beat; after a slow capture don't try to catch up, just go on.
        next += period;
        const auto now = Clock::now();
        if (next < now) next = now;
        else std::this_thread::sleep_until(next);
    }
}

}
