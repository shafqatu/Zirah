#include "pwstream.h"

#include <QDateTime>
#include <QPainter>
#include <QtEndian>

#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>
#include <spa/utils/result.h>

#include <cerrno>
#include <mutex>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

// QImage's ARGB32 is a 32-bit 0xAARRGGBB word, which a little-endian machine
// keeps as the bytes B G R A: PipeWire's BGRA (and BGRx when A is ignored).
static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN, "frames are handed to PipeWire as BGRA bytes");

namespace portal
{
namespace
{
std::once_flag g_initOnce;

uint64_t monotonicNs()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * 1000000000ull + uint64_t(ts.tv_nsec);
}

// One EnumFormat: raw video in this pixel format and size, at any rate up to maxFps
// (framerate 0/1 says frames come when they come, as screen sharing does)
const spa_pod *buildFormat(spa_pod_builder *b, uint32_t format, QSize size, int maxFps)
{
    spa_rectangle rect{uint32_t(size.width()), uint32_t(size.height())};
    spa_fraction variable{0, 1};
    spa_fraction deflt{uint32_t(qMin(30, maxFps)), 1};
    spa_fraction lowest{1, 1};
    spa_fraction highest{uint32_t(maxFps), 1};
    return static_cast<const spa_pod *>(spa_pod_builder_add_object(b,
        SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
        SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format, SPA_POD_Id(format),
        SPA_FORMAT_VIDEO_size, SPA_POD_Rectangle(&rect),
        SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&variable),
        SPA_FORMAT_VIDEO_maxFramerate, SPA_POD_CHOICE_RANGE_Fraction(&deflt, &lowest, &highest)));
}

void onCoreError(void *data, uint32_t id, int, int res, const char *message)
{
    auto *pw = static_cast<PwCore *>(data);
    qWarning("xdg-desktop-portal-zirah: PipeWire: %s", message);
    // The daemon went away (restarted, or the session is ending): connect afresh next time
    if (id == PW_ID_CORE && res == -EPIPE) pw->broken = true;
}

const pw_core_events g_coreEvents = [] {
    pw_core_events e{};
    e.version = PW_VERSION_CORE_EVENTS;
    e.error = onCoreError;
    return e;
}();
}

// ---- the connection ------------------------------------------------------------------

PwCore *PwCore::get(QString *error)
{
    std::call_once(g_initOnce, [] { pw_init(nullptr, nullptr); });
    static PwCore instance;
    if (instance.core && instance.broken && instance.streams.load() == 0) instance.disconnect();
    if (!instance.core && !instance.connect(error)) return nullptr;
    if (instance.broken) {
        if (error) *error = QStringLiteral("PipeWire stopped");
        return nullptr;
    }
    return &instance;
}

bool PwCore::connect(QString *error)
{
    if (!loop) {
        loop = pw_thread_loop_new("zirah-portal-pw", nullptr);
        if (!loop || pw_thread_loop_start(loop) < 0) {
            if (error) *error = QStringLiteral("can't start PipeWire's thread");
            return false;
        }
    }
    pw_thread_loop_lock(loop);
    context = pw_context_new(pw_thread_loop_get_loop(loop), nullptr, 0);
    core = context ? pw_context_connect(context, nullptr, 0) : nullptr;
    if (!core) {
        if (context) pw_context_destroy(context);
        context = nullptr;
        pw_thread_loop_unlock(loop);
        if (error) *error = QStringLiteral("PipeWire isn't running");
        return false;
    }
    m_listener = new spa_hook{};
    pw_core_add_listener(core, m_listener, &g_coreEvents, this);
    broken = false;
    pw_thread_loop_unlock(loop);
    return true;
}

void PwCore::disconnect()
{
    pw_thread_loop_lock(loop);
    if (m_listener) spa_hook_remove(m_listener);
    delete m_listener;
    m_listener = nullptr;
    if (core) pw_core_disconnect(core);
    if (context) pw_context_destroy(context);
    core = nullptr;
    context = nullptr;
    pw_thread_loop_unlock(loop);
}

// ---- one stream ----------------------------------------------------------------------

struct PwStream::Callbacks
{
    static void state(void *data, pw_stream_state old, pw_stream_state state, const char *error)
    {
        static_cast<PwStream *>(data)->onState(old, state, error);
    }
    static void param(void *data, uint32_t id, const spa_pod *param)
    {
        static_cast<PwStream *>(data)->onParam(id, param);
    }
    static void addBuffer(void *data, pw_buffer *buffer) { static_cast<PwStream *>(data)->onAddBuffer(buffer); }
    static void removeBuffer(void *data, pw_buffer *buffer) { static_cast<PwStream *>(data)->onRemoveBuffer(buffer); }
    static void process(void *data) { static_cast<PwStream *>(data)->onProcess(); }
    static const pw_stream_events events;
};

const pw_stream_events PwStream::Callbacks::events = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.state_changed = &Callbacks::state;
    e.param_changed = &Callbacks::param;
    e.add_buffer = &Callbacks::addBuffer;
    e.remove_buffer = &Callbacks::removeBuffer;
    e.process = &Callbacks::process;
    return e;
}();

PwStream::PwStream(QObject *parent) : QObject(parent), m_nodeId(SPA_ID_INVALID) {}

PwStream::~PwStream()
{
    stop();
}

bool PwStream::start(const QString &name, const QString &description, QSize size, int maxFps, QString *error)
{
    if (m_stream) return true;
    if (size.isEmpty()) {
        if (error) *error = QStringLiteral("nothing to show");
        return false;
    }
    m_pw = PwCore::get(error);
    if (!m_pw) return false;
    m_maxFps = qBound(1, maxFps, 120);
    m_fps = qMin(30, m_maxFps);

    pw_thread_loop_lock(m_pw->loop);
    pw_properties *props = pw_properties_new(
        PW_KEY_MEDIA_CLASS, "Video/Source",
        PW_KEY_MEDIA_ROLE, "Screen",       // not a camera: apps listing cameras skip it
        PW_KEY_NODE_NAME, name.toUtf8().constData(),
        PW_KEY_NODE_DESCRIPTION, description.toUtf8().constData(),
        PW_KEY_MEDIA_NAME, description.toUtf8().constData(),
        nullptr);
    m_stream = pw_stream_new(m_pw->core, name.toUtf8().constData(), props);
    if (!m_stream) {
        pw_thread_loop_unlock(m_pw->loop);
        if (error) *error = QStringLiteral("PipeWire refused the stream");
        return false;
    }
    m_listener = new spa_hook{};
    pw_stream_add_listener(m_stream, m_listener, &Callbacks::events, this);

    uint8_t buffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
    // BGRx first: a share is opaque, and every reader takes it; BGRA for those who want alpha
    const spa_pod *params[2] = {buildFormat(&b, SPA_VIDEO_FORMAT_BGRx, size, m_maxFps),
                                buildFormat(&b, SPA_VIDEO_FORMAT_BGRA, size, m_maxFps)};
    m_offered = size;
    m_offeredAt = QDateTime::currentMSecsSinceEpoch();
    // We drive the graph (each frame starts a cycle) and allocate the memfd buffers ourselves
    const int res = pw_stream_connect(m_stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                                      pw_stream_flags(PW_STREAM_FLAG_DRIVER | PW_STREAM_FLAG_ALLOC_BUFFERS), params, 2);
    if (res < 0) {
        spa_hook_remove(m_listener);
        delete m_listener;
        m_listener = nullptr;
        pw_stream_destroy(m_stream);
        m_stream = nullptr;
        pw_thread_loop_unlock(m_pw->loop);
        if (error) *error = QString::fromUtf8(spa_strerror(res));
        return false;
    }
    ++m_pw->streams;
    pw_thread_loop_unlock(m_pw->loop);
    return true;
}

void PwStream::stop()
{
    if (!m_stream) return;
    pw_thread_loop_lock(m_pw->loop);
    spa_hook_remove(m_listener);
    delete m_listener;
    m_listener = nullptr;
    pw_stream_disconnect(m_stream);
    pw_stream_destroy(m_stream);
    m_stream = nullptr;
    --m_pw->streams;
    pw_thread_loop_unlock(m_pw->loop);
    m_streaming = false;
}

QSize PwStream::negotiatedSize() const
{
    QMutexLocker lock(&m_frameLock);
    return m_size;
}

void PwStream::offerFormats(QSize size)
{
    uint8_t buffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
    const spa_pod *params[2] = {buildFormat(&b, SPA_VIDEO_FORMAT_BGRx, size, m_maxFps),
                                buildFormat(&b, SPA_VIDEO_FORMAT_BGRA, size, m_maxFps)};
    m_offered = size;
    m_offeredAt = QDateTime::currentMSecsSinceEpoch();
    // Replacing EnumFormat makes the reader agree on the new size
    pw_stream_update_params(m_stream, params, 2);
}

void PwStream::submit(const QImage &frame)
{
    if (frame.isNull()) return;
    {
        QMutexLocker lock(&m_frameLock);
        m_frame = frame;
        m_fresh = true;
    }
    if (!m_stream) return;
    pw_thread_loop_lock(m_pw->loop);
    if (m_stream) {
        // A window was resized: offer its new size, but not more than four times a
        // second while it's being dragged (each offer makes the reader start over)
        if (frame.size() != m_offered && QDateTime::currentMSecsSinceEpoch() - m_offeredAt > 250)
            offerFormats(frame.size());
        if (m_streaming) pw_stream_trigger_process(m_stream);
    }
    pw_thread_loop_unlock(m_pw->loop);
}

void PwStream::onState(int, int state, const char *error)
{
    switch (state) {
    case PW_STREAM_STATE_ERROR:
        m_streaming = false;
        emit failed(QString::fromUtf8(error ? error : "PipeWire stream error"));
        break;
    case PW_STREAM_STATE_PAUSED:
        if (!m_readySent) {
            const uint32_t id = pw_stream_get_node_id(m_stream);
            if (id != SPA_ID_INVALID) {
                m_readySent = true;
                m_nodeId = id;
                emit ready(id);
            }
        }
        if (m_streaming.exchange(false)) emit streamingChanged(false);
        break;
    case PW_STREAM_STATE_STREAMING:
        if (!m_streaming.exchange(true)) emit streamingChanged(true);
        break;
    case PW_STREAM_STATE_UNCONNECTED:
        if (m_readySent && m_streaming.exchange(false)) emit streamingChanged(false);
        break;
    default:
        break;
    }
}

void PwStream::onParam(uint32_t id, const spa_pod *param)
{
    if (!param || id != SPA_PARAM_Format) return;
    uint32_t mediaType = 0, mediaSubtype = 0;
    if (spa_format_parse(param, &mediaType, &mediaSubtype) < 0) return;
    if (mediaType != SPA_MEDIA_TYPE_video || mediaSubtype != SPA_MEDIA_SUBTYPE_raw) return;
    spa_video_info_raw info{};
    if (spa_format_video_raw_parse(param, &info) < 0) return;
    {
        QMutexLocker lock(&m_frameLock);
        m_size = QSize(int(info.size.width), int(info.size.height));
        m_format = info.format;
    }
    // The reader's rate: its maximum if it set one, else its rate, else 30
    int fps = 0;
    if (info.max_framerate.denom && info.max_framerate.num) fps = int(info.max_framerate.num / info.max_framerate.denom);
    if (fps <= 0 && info.framerate.denom && info.framerate.num) fps = int(info.framerate.num / info.framerate.denom);
    m_fps = qBound(1, fps > 0 ? fps : 30, m_maxFps);

    const int stride = int(info.size.width) * 4;
    const int size = stride * int(info.size.height);
    uint8_t buffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof buffer);
    const spa_pod *params[2];
    params[0] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
        SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
        SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 8),
        SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
        SPA_PARAM_BUFFERS_size, SPA_POD_Int(size),
        SPA_PARAM_BUFFERS_stride, SPA_POD_Int(stride),
        SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(1 << SPA_DATA_MemFd)));
    params[1] = static_cast<const spa_pod *>(spa_pod_builder_add_object(&b,
        SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
        SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
        SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_header))));
    pw_stream_update_params(m_stream, params, 2);
}

void PwStream::onAddBuffer(pw_buffer *buffer)
{
    spa_data *d = buffer->buffer->datas;
    if (!(d[0].type & (1u << SPA_DATA_MemFd))) {
        qWarning("xdg-desktop-portal-zirah: the reader wants buffers we can't make (type %u)", d[0].type);
        return;
    }
    QSize size;
    {
        QMutexLocker lock(&m_frameLock);
        size = m_size;
    }
    const uint32_t stride = uint32_t(size.width()) * 4;
    const uint32_t bytes = stride * uint32_t(size.height());
    const int fd = memfd_create("zirah-screen-share", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return;
    if (ftruncate(fd, bytes) < 0) {
        ::close(fd);
        return;
    }
    // The reader maps the same memory: it can't be shrunk under its feet
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL);
    void *data = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        ::close(fd);
        return;
    }
    d[0].type = SPA_DATA_MemFd;
    d[0].flags = SPA_DATA_FLAG_READABLE;
    d[0].fd = fd;
    d[0].mapoffset = 0;
    d[0].maxsize = bytes;
    d[0].data = data;
    d[0].chunk->offset = 0;
    d[0].chunk->size = bytes;
    d[0].chunk->stride = int32_t(stride);
    d[0].chunk->flags = 0;
}

void PwStream::onRemoveBuffer(pw_buffer *buffer)
{
    spa_data *d = buffer->buffer->datas;
    if (d[0].type != SPA_DATA_MemFd) return;
    if (d[0].data) munmap(d[0].data, d[0].maxsize);
    if (d[0].fd >= 0) ::close(int(d[0].fd));
    d[0].data = nullptr;
    d[0].fd = -1;
}

void PwStream::onProcess()
{
    QImage frame;
    QSize size;
    {
        QMutexLocker lock(&m_frameLock);
        if (!m_fresh) return;
        frame = m_frame;
        size = m_size;
        m_fresh = false;
    }
    if (frame.isNull() || size.isEmpty()) return;
    pw_buffer *buffer = pw_stream_dequeue_buffer(m_stream);
    if (!buffer) return;   // the reader still holds them all: this frame is dropped
    spa_buffer *buf = buffer->buffer;
    spa_data &d = buf->datas[0];
    const int stride = size.width() * 4;
    if (!d.data || d.maxsize < uint32_t(stride * size.height())) {
        d.chunk->size = 0;
        pw_stream_queue_buffer(m_stream, buffer);
        return;
    }
    QImage target(static_cast<uchar *>(d.data), size.width(), size.height(), stride, QImage::Format_ARGB32_Premultiplied);
    if (frame.size() == size && (frame.format() == QImage::Format_ARGB32_Premultiplied || frame.format() == QImage::Format_ARGB32)) {
        const int row = size.width() * 4;
        for (int y = 0; y < size.height(); ++y)
            std::memcpy(target.scanLine(y), frame.constScanLine(y), size_t(row));
    } else {
        // Not the agreed size yet (a window is being resized): fit it, with black around
        target.fill(Qt::black);
        QPainter p(&target);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QImage plain = frame;
        plain.setDevicePixelRatio(1);
        const QSize fitted = plain.size().scaled(size, Qt::KeepAspectRatio);
        p.drawImage(QRect(QPoint((size.width() - fitted.width()) / 2, (size.height() - fitted.height()) / 2), fitted), plain);
    }
    d.chunk->offset = 0;
    d.chunk->size = uint32_t(stride * size.height());
    d.chunk->stride = stride;
    d.chunk->flags = 0;
    if (auto *h = static_cast<spa_meta_header *>(spa_buffer_find_meta_data(buf, SPA_META_Header, sizeof(spa_meta_header)))) {
        h->pts = int64_t(monotonicNs());
        h->flags = 0;
        h->seq = m_seq++;
        h->dts_offset = 0;
    }
    pw_stream_queue_buffer(m_stream, buffer);
    ++m_sent;
}
}
