#include "sharestream.h"
#include "pwstream.h"

#include <QElapsedTimer>
#include <QMutexLocker>

namespace portal
{
ShareStream::ShareStream(GrabberFactory factory, const Target &target, int flags, const QString &label,
                         const QString &description, QObject *parent)
    : QObject(parent), m_factory(std::move(factory)), m_target(target), m_flags(flags), m_label(label), m_description(description)
{
}

ShareStream::~ShareStream()
{
    stop();
}

void ShareStream::start()
{
    if (m_worker) return;
    m_stream = new PwStream(this);
    connect(m_stream, &PwStream::ready, this, [this](quint32 id) {
        m_ready = true;
        emit ready(id);
    });
    connect(m_stream, &PwStream::failed, this, [this](const QString &why) {
        if (m_ready) emit ended(why);
        else emit failed(why);
    });
    // A reader came: don't wait out the worker's idle nap
    connect(m_stream, &PwStream::streamingChanged, this, [this](bool on) {
        if (on && m_worker) m_worker->wake();
    });
    m_worker = new Worker(this);
    connect(m_worker, &Worker::firstFrame, this, &ShareStream::onFirstFrame);
    connect(m_worker, &Worker::firstFailed, this, &ShareStream::failed);
    connect(m_worker, &Worker::ended, this, &ShareStream::ended);
    m_worker->start();
}

void ShareStream::onFirstFrame(QSize pixels, QRect logical)
{
    m_pixels = pixels;
    m_logical = logical;
    QString error;
    if (!m_stream->start(QStringLiteral("zirah-screen-share"), m_description, pixels, 60, &error)) emit failed(error);
}

void ShareStream::stop()
{
    if (m_worker) {
        m_worker->requestStop();
        m_worker->wait();
        delete m_worker;
        m_worker = nullptr;
    }
    if (m_stream) m_stream->stop();
}

// ---- the worker ------------------------------------------------------------------------

ShareStream::Worker::Worker(ShareStream *owner)
    : m_factory(owner->m_factory), m_target(owner->m_target), m_flags(owner->m_flags), m_label(owner->m_label),
      m_stream(owner->m_stream)
{
}

void ShareStream::Worker::requestStop()
{
    m_stop = true;
    wake();
}

void ShareStream::Worker::wake()
{
    QMutexLocker lock(&m_lock);
    m_wake.wakeAll();
}

bool ShareStream::Worker::sleepFor(int ms)
{
    QMutexLocker lock(&m_lock);
    if (m_stop) return false;
    m_wake.wait(&m_lock, ms);
    return !m_stop;
}

void ShareStream::Worker::run()
{
    // The capture client is made here: one per thread, with its own Wayland queue
    std::unique_ptr<Grabber> grabber = m_factory ? m_factory() : nullptr;
    if (!grabber || !grabber->available()) {
        emit firstFailed(QStringLiteral("unavailable"));
        return;
    }
    grabber->setLabel(m_label);

    // A first picture tells the size the node offers. It isn't flagged as a
    // stream: nothing is shared until a reader connects.
    Grab g;
    for (int tries = 0; tries < 5; ++tries) {
        g = grabber->grab(m_target, m_flags & ~GrabStream);
        if (g.fail != Grab::Busy) break;
        if (!sleepFor(50)) return;
    }
    if (!g.ok()) {
        emit firstFailed(g.error.isEmpty() ? QStringLiteral("failed") : g.error);
        return;
    }
    QSize lastSize = g.image.size();
    emit firstFrame(lastSize, g.logical);

    int failures = 0;
    bool blackSent = false;
    while (!m_stop) {
        if (!m_stream->streaming()) {
            if (!sleepFor(100)) break;
            continue;
        }
        const int interval = 1000 / qMax(1, m_stream->frameRate());
        QElapsedTimer clock;
        clock.start();
        g = grabber->grab(m_target, m_flags | GrabStream);
        if (g.ok()) {
            lastSize = g.image.size();
            m_stream->submit(g.image);
            failures = 0;
            blackSent = false;
        } else if (g.fail == Grab::Gone) {
            emit ended(QStringLiteral("gone"));
            return;
        } else if (g.fail == Grab::Locked) {
            // The session is locked: the reader sees black until it's unlocked
            if (!blackSent) {
                QImage black(lastSize, QImage::Format_ARGB32_Premultiplied);
                black.fill(Qt::black);
                m_stream->submit(black);
                blackSent = true;
            }
            if (!sleepFor(500)) break;
            continue;
        } else if (g.fail != Grab::Busy && ++failures >= 50) {
            emit ended(g.error.isEmpty() ? QStringLiteral("failed") : g.error);
            return;
        }
        const int left = interval - int(clock.elapsed());
        if (left > 0 && !sleepFor(left)) break;
    }
}
}
