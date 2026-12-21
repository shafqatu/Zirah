#include "pw.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#include <QHash>
#include <QMetaObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <ctime>

namespace Cam
{
namespace
{
qint64 nowUsec()
{
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return qint64(ts.tv_sec) * 1000000 + ts.tv_nsec / 1000;
}

AVPixelFormat avFormat(uint32_t spa)
{
    switch (spa) {
    case SPA_VIDEO_FORMAT_YUY2: return AV_PIX_FMT_YUYV422;
    case SPA_VIDEO_FORMAT_UYVY: return AV_PIX_FMT_UYVY422;
    case SPA_VIDEO_FORMAT_YVYU: return AV_PIX_FMT_YVYU422;
    case SPA_VIDEO_FORMAT_NV12: return AV_PIX_FMT_NV12;
    case SPA_VIDEO_FORMAT_NV21: return AV_PIX_FMT_NV21;
    case SPA_VIDEO_FORMAT_I420: return AV_PIX_FMT_YUV420P;
    case SPA_VIDEO_FORMAT_YV12: return AV_PIX_FMT_YUV420P;   // planes swapped below
    case SPA_VIDEO_FORMAT_RGBx: return AV_PIX_FMT_RGB0;
    case SPA_VIDEO_FORMAT_BGRx: return AV_PIX_FMT_BGR0;
    case SPA_VIDEO_FORMAT_xRGB: return AV_PIX_FMT_0RGB;
    case SPA_VIDEO_FORMAT_xBGR: return AV_PIX_FMT_0BGR;
    case SPA_VIDEO_FORMAT_RGBA: return AV_PIX_FMT_RGBA;
    case SPA_VIDEO_FORMAT_BGRA: return AV_PIX_FMT_BGRA;
    case SPA_VIDEO_FORMAT_RGB: return AV_PIX_FMT_RGB24;
    case SPA_VIDEO_FORMAT_BGR: return AV_PIX_FMT_BGR24;
    case SPA_VIDEO_FORMAT_GRAY8: return AV_PIX_FMT_GRAY8;
    default: return AV_PIX_FMT_NONE;
    }
}

void initPipeWire()
{
    static std::once_flag once;
    std::call_once(once, [] { pw_init(nullptr, nullptr); });
}
}

struct Pw::Impl
{
    Pw *q = nullptr;
    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    spa_hook coreListener{};
    pw_registry *registry = nullptr;
    spa_hook registryListener{};

    // The registry's cameras and microphones (guarded by mutex)
    mutable std::mutex mutex;
    QHash<uint32_t, CameraInfo> cams;
    QHash<uint32_t, QPair<QString, QString>> mics;   // id → (node.name, description)

    // The picture
    pw_stream *video = nullptr;
    spa_hook videoListener{};
    spa_video_info format{};
    bool mjpg = false;
    int width = 0, height = 0;
    AVPixelFormat srcFormat = AV_PIX_FMT_NONE;
    bool swapUV = false;
    SwsContext *sws = nullptr;
    AVPixelFormat swsFrom = AV_PIX_FMT_NONE;
    int swsW = 0, swsH = 0;
    AVCodecContext *decoder = nullptr;
    AVFrame *decoded = nullptr;
    QImage latest;               // guarded by mutex
    FrameSink frameSink;         // guarded by mutex
    std::atomic<bool> pending{false};
    bool flowed = false;

    // The sound
    pw_stream *sound = nullptr;
    spa_hook soundListener{};
    SoundSink soundSink;         // set before the stream connects, cleared after it's gone
    std::vector<float> stereo;

    ~Impl()
    {
        if (sws) sws_freeContext(sws);
        if (decoder) avcodec_free_context(&decoder);
        if (decoded) av_frame_free(&decoded);
    }

    // ---- on PipeWire's thread ----
    static void onGlobal(void *data, uint32_t id, uint32_t, const char *type, uint32_t, const spa_dict *props)
    {
        auto *d = static_cast<Impl *>(data);
        if (!props || qstrcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;
        const char *cls = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
        const char *name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
        if (!cls || !name) return;
        auto str = [props](const char *key) { const char *v = spa_dict_lookup(props, key); return v ? QString::fromUtf8(v) : QString(); };
        QString label = str(PW_KEY_NODE_DESCRIPTION);
        if (label.isEmpty()) label = str(PW_KEY_NODE_NICK);
        if (label.isEmpty()) label = QString::fromUtf8(name);
        // Cameras only: a device's node, not a picture an app makes (a screen share, a
        // virtual camera), as the top bar's light counts them
        const bool appPicture = (spa_dict_lookup(props, "device.id") == nullptr
                                 && (spa_dict_lookup(props, PW_KEY_APP_NAME) || spa_dict_lookup(props, PW_KEY_APP_PROCESS_BINARY)))
                                || qstrcmp(spa_dict_lookup(props, PW_KEY_MEDIA_ROLE), "Screen") == 0;
        if (qstrcmp(cls, "Video/Source") == 0 && !appPicture) {
            CameraInfo c;
            c.name = QString::fromUtf8(name);
            c.label = label;
            c.api = str(PW_KEY_DEVICE_API);
            if (c.api.isEmpty()) c.api = c.name.startsWith(QLatin1String("libcamera")) ? QStringLiteral("libcamera") : QStringLiteral("v4l2");
            const QString location = str("api.libcamera.location");
            const QString bus = str("api.v4l2.cap.bus_info") + str(PW_KEY_DEVICE_BUS) + str("device.bus-path");
            if (location == QLatin1String("front")) c.place = QStringLiteral("front");
            else if (location == QLatin1String("back")) c.place = QStringLiteral("back");
            else if (location == QLatin1String("external") || bus.contains(QLatin1String("usb"))) c.place = QStringLiteral("usb");
            c.path = str("api.v4l2.path");
            static const QRegularExpression ir(QStringLiteral("\\b(IR|infrared)\\b"), QRegularExpression::CaseInsensitiveOption);
            c.infrared = ir.match(label).hasMatch();
            {
                std::lock_guard<std::mutex> g(d->mutex);
                d->cams.insert(id, c);
            }
            QMetaObject::invokeMethod(d->q, [q = d->q] { emit q->devicesChanged(); }, Qt::QueuedConnection);
        } else if (qstrcmp(cls, "Audio/Source") == 0) {
            {
                std::lock_guard<std::mutex> g(d->mutex);
                d->mics.insert(id, {QString::fromUtf8(name), label});
            }
            QMetaObject::invokeMethod(d->q, [q = d->q] { emit q->devicesChanged(); }, Qt::QueuedConnection);
        }
    }

    static void onGlobalRemove(void *data, uint32_t id)
    {
        auto *d = static_cast<Impl *>(data);
        bool was = false;
        {
            std::lock_guard<std::mutex> g(d->mutex);
            was = d->cams.remove(id) + d->mics.remove(id) > 0;
        }
        if (was) QMetaObject::invokeMethod(d->q, [q = d->q] { emit q->devicesChanged(); }, Qt::QueuedConnection);
    }

    static void onCoreError(void *data, uint32_t id, int, int res, const char *)
    {
        auto *d = static_cast<Impl *>(data);
        if (id == PW_ID_CORE && res == -EPIPE)
            QMetaObject::invokeMethod(d->q, [q = d->q] { emit q->streamError(tr("PipeWire stopped.")); }, Qt::QueuedConnection);
    }

    static void onVideoParam(void *data, uint32_t id, const spa_pod *param)
    {
        auto *d = static_cast<Impl *>(data);
        if (!param || id != SPA_PARAM_Format) return;
        spa_video_info info{};
        if (spa_format_parse(param, &info.media_type, &info.media_subtype) < 0 || info.media_type != SPA_MEDIA_TYPE_video) return;
        d->mjpg = info.media_subtype == SPA_MEDIA_SUBTYPE_mjpg;
        if (d->mjpg) {
            spa_format_video_mjpg_parse(param, &info.info.mjpg);
            d->width = int(info.info.mjpg.size.width);
            d->height = int(info.info.mjpg.size.height);
            if (!d->decoder) {
                const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG);
                d->decoder = codec ? avcodec_alloc_context3(codec) : nullptr;
                if (d->decoder && avcodec_open2(d->decoder, codec, nullptr) < 0) avcodec_free_context(&d->decoder);
                d->decoded = av_frame_alloc();
            }
        } else if (info.media_subtype == SPA_MEDIA_SUBTYPE_raw) {
            spa_format_video_raw_parse(param, &info.info.raw);
            d->width = int(info.info.raw.size.width);
            d->height = int(info.info.raw.size.height);
            d->srcFormat = avFormat(info.info.raw.format);
            d->swapUV = info.info.raw.format == SPA_VIDEO_FORMAT_YV12;
        } else {
            return;
        }
        d->format = info;
        // Buffers in ordinary memory, mapped for reading
        uint8_t buffer[1024];
        spa_pod_builder b{};
        spa_pod_builder_init(&b, buffer, sizeof buffer);
        const spa_pod *params[1] = {static_cast<const spa_pod *>(spa_pod_builder_add_object(
            &b, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers, SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 16),
            SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd))))};
        pw_stream_update_params(d->video, params, 1);
    }

    bool toRgb(const uint8_t *const src[4], const int stride[4], AVPixelFormat from, QImage &out)
    {
        if (!sws || swsFrom != from || swsW != width || swsH != height) {
            if (sws) sws_freeContext(sws);
            sws = sws_getContext(width, height, from, width, height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            swsFrom = from;
            swsW = width;
            swsH = height;
        }
        if (!sws) return false;
        out = QImage(width, height, QImage::Format_RGB32);
        if (out.isNull()) return false;
        uint8_t *dst[4] = {out.bits(), nullptr, nullptr, nullptr};
        int dstStride[4] = {int(out.bytesPerLine()), 0, 0, 0};
        sws_scale(sws, src, stride, 0, height, dst, dstStride);
        return true;
    }

    static void onVideoProcess(void *data)
    {
        auto *d = static_cast<Impl *>(data);
        pw_buffer *b = pw_stream_dequeue_buffer(d->video);
        if (!b) return;
        spa_buffer *buf = b->buffer;
        QImage picture;
        if (buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk && d->width > 0 && d->height > 0) {
            const spa_data &sd = buf->datas[0];
            const uint32_t offset = std::min(sd.chunk->offset, sd.maxsize);
            const uint32_t size = std::min(sd.chunk->size, sd.maxsize - offset);
            const auto *base = static_cast<const uint8_t *>(sd.data) + offset;
            if (d->mjpg) {
                if (d->decoder && size > 0) {
                    AVPacket *pkt = av_packet_alloc();
                    if (pkt && av_new_packet(pkt, int(size)) == 0) {
                        memcpy(pkt->data, base, size);
                        if (avcodec_send_packet(d->decoder, pkt) == 0 && avcodec_receive_frame(d->decoder, d->decoded) == 0) {
                            d->width = d->decoded->width;
                            d->height = d->decoded->height;
                            d->toRgb(d->decoded->data, d->decoded->linesize, AVPixelFormat(d->decoded->format), picture);
                            av_frame_unref(d->decoded);
                        }
                    }
                    av_packet_free(&pkt);
                }
            } else if (d->srcFormat != AV_PIX_FMT_NONE) {
                const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(d->srcFormat);
                int stride0 = sd.chunk->stride > 0 ? sd.chunk->stride : 0;
                const uint8_t *src[4] = {base, nullptr, nullptr, nullptr};
                int stride[4] = {0, 0, 0, 0};
                int linesizes[4] = {0, 0, 0, 0};
                av_image_fill_linesizes(linesizes, d->srcFormat, d->width);
                if (stride0 == 0) stride0 = linesizes[0];
                stride[0] = stride0;
                const int planes = av_pix_fmt_count_planes(d->srcFormat);
                if (planes > 1) {
                    const int chromaH = desc ? AV_CEIL_RSHIFT(d->height, desc->log2_chroma_h) : d->height / 2;
                    // Each plane in its own data, or one after another in the first
                    for (int p = 1; p < planes; ++p) {
                        const int ratio = linesizes[0] > 0 ? std::max(1, linesizes[0] / std::max(1, linesizes[p])) : 2;
                        stride[p] = std::max(1, stride0 / ratio);
                        if (uint32_t(p) < buf->n_datas && buf->datas[p].data && buf->datas[p].chunk) {
                            src[p] = static_cast<const uint8_t *>(buf->datas[p].data) + buf->datas[p].chunk->offset;
                            if (buf->datas[p].chunk->stride > 0) stride[p] = buf->datas[p].chunk->stride;
                        } else {
                            src[p] = (p == 1 ? base + size_t(stride0) * d->height : src[p - 1] + size_t(stride[p - 1]) * chromaH);
                        }
                    }
                    if (d->swapUV && planes == 3) std::swap(src[1], src[2]);
                    const size_t need = size_t(stride0) * d->height + (planes > 1 ? size_t(stride[1]) * chromaH * (planes - 1) : 0);
                    if (buf->n_datas == 1 && size < need) src[0] = nullptr;   // a short buffer
                } else if (size < uint32_t(stride0) * uint32_t(d->height)) {
                    src[0] = nullptr;
                }
                if (src[0]) d->toRgb(src, stride, d->srcFormat, picture);
            }
        }
        pw_stream_queue_buffer(d->video, b);
        if (picture.isNull()) return;
        const qint64 t = nowUsec();
        FrameSink sink;
        {
            std::lock_guard<std::mutex> g(d->mutex);
            d->latest = picture;
            sink = d->frameSink;
        }
        if (sink) sink(picture, t);
        if (!d->flowed) {
            d->flowed = true;
            QMetaObject::invokeMethod(d->q, [q = d->q] { q->m_flowing = true; emit q->flowingChanged(); }, Qt::QueuedConnection);
        }
        if (!d->pending.exchange(true))
            QMetaObject::invokeMethod(d->q, [d] { d->pending = false; emit d->q->frameArrived(); }, Qt::QueuedConnection);
    }

    static void onVideoState(void *data, pw_stream_state old, pw_stream_state state, const char *error)
    {
        auto *d = static_cast<Impl *>(data);
        if (state == PW_STREAM_STATE_ERROR) {
            const QString why = error && *error ? QString::fromUtf8(error) : QString();
            // No link made: the question was answered "Don't allow", or the camera went
            const QString text = why == QLatin1String("target not found")
                                     ? tr("It wasn't allowed this time, or the camera went away.")
                                     : why.isEmpty() ? tr("The camera stopped.") : tr("The camera stopped (%1).").arg(why);
            QMetaObject::invokeMethod(d->q, [q = d->q, text] { emit q->streamError(text); }, Qt::QueuedConnection);
        } else if (old == PW_STREAM_STATE_STREAMING && (state == PW_STREAM_STATE_PAUSED || state == PW_STREAM_STATE_UNCONNECTED)) {
            // The link was cut while pictures came: the top bar's Stop, or the camera went
            d->flowed = false;
            QMetaObject::invokeMethod(d->q, [q = d->q] {
                q->m_flowing = false;
                emit q->flowingChanged();
                emit q->streamError(tr("It was stopped from the top bar, or the camera went away."));
            }, Qt::QueuedConnection);
        }
    }

    static void onSoundProcess(void *data)
    {
        auto *d = static_cast<Impl *>(data);
        pw_buffer *b = pw_stream_dequeue_buffer(d->sound);
        if (!b) return;
        spa_buffer *buf = b->buffer;
        if (buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk) {
            const spa_data &sd = buf->datas[0];
            const uint32_t offset = std::min(sd.chunk->offset, sd.maxsize);
            const uint32_t size = std::min(sd.chunk->size, sd.maxsize - offset);
            const int frames = int(size / (sizeof(float) * 2));
            const auto *x = reinterpret_cast<const float *>(static_cast<const uint8_t *>(sd.data) + offset);
            float peak = 0.0f;
            for (int i = 0; i < frames * 2; ++i) peak = std::max(peak, std::fabs(x[i]));
            d->q->m_level = std::min(1.0f, peak);
            if (frames > 0 && d->soundSink) d->soundSink(x, frames);
        }
        pw_stream_queue_buffer(d->sound, b);
    }
};

namespace
{
const pw_registry_events kRegistryEvents = {
    .version = PW_VERSION_REGISTRY_EVENTS,
    .global = &Pw::Impl::onGlobal,
    .global_remove = &Pw::Impl::onGlobalRemove,
};
const pw_core_events kCoreEvents = {
    .version = PW_VERSION_CORE_EVENTS,
    .error = &Pw::Impl::onCoreError,
};
const pw_stream_events kVideoEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .state_changed = &Pw::Impl::onVideoState,
    .param_changed = &Pw::Impl::onVideoParam,
    .process = &Pw::Impl::onVideoProcess,
};
const pw_stream_events kSoundEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .process = &Pw::Impl::onSoundProcess,
};
}

Pw *Pw::instance()
{
    static Pw *one = new Pw;
    return one;
}

Pw::Pw() : d(std::make_unique<Impl>())
{
    d->q = this;
}

Pw::~Pw()
{
    if (d->loop) pw_thread_loop_stop(d->loop);
    if (d->video) pw_stream_destroy(d->video);
    if (d->sound) pw_stream_destroy(d->sound);
    if (d->registry) pw_proxy_destroy(reinterpret_cast<pw_proxy *>(d->registry));
    if (d->core) pw_core_disconnect(d->core);
    if (d->context) pw_context_destroy(d->context);
    if (d->loop) pw_thread_loop_destroy(d->loop);
}

bool Pw::connect()
{
    if (m_connected) return true;
    if (qEnvironmentVariableIsSet("ZIRAH_CAMERA_NO_PIPEWIRE")) return false;
    initPipeWire();
    if (!d->loop) {
        d->loop = pw_thread_loop_new("zirah-camera", nullptr);
        if (!d->loop) return false;
        d->context = pw_context_new(pw_thread_loop_get_loop(d->loop), nullptr, 0);
        if (!d->context) return false;
        if (pw_thread_loop_start(d->loop) < 0) return false;
    }
    pw_thread_loop_lock(d->loop);
    d->core = pw_context_connect(d->context, pw_properties_new(PW_KEY_APP_NAME, "Zirah Camera", PW_KEY_APP_ID, "org.zirah.Camera", nullptr), 0);
    if (d->core) {
        pw_core_add_listener(d->core, &d->coreListener, &kCoreEvents, d.get());
        d->registry = pw_core_get_registry(d->core, PW_VERSION_REGISTRY, 0);
        pw_registry_add_listener(d->registry, &d->registryListener, &kRegistryEvents, d.get());
    }
    pw_thread_loop_unlock(d->loop);
    m_connected = d->core != nullptr;
    return m_connected;
}

QList<CameraInfo> Pw::cameras() const
{
    std::lock_guard<std::mutex> g(d->mutex);
    QList<CameraInfo> out = d->cams.values();
    // Built-in first (front, back), then USB, each by name
    auto rank = [](const CameraInfo &c) { return c.infrared ? 3 : c.place == QLatin1String("usb") ? 2 : c.place == QLatin1String("back") ? 1 : 0; };
    std::sort(out.begin(), out.end(), [&](const CameraInfo &a, const CameraInfo &b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a.label.localeAwareCompare(b.label) < 0;
    });
    return out;
}

QVariantList Pw::microphones() const
{
    std::lock_guard<std::mutex> g(d->mutex);
    QVariantList out;
    for (const auto &m : d->mics) out << QVariantMap{{"name", m.first}, {"label", m.second}};
    return out;
}

QImage Pw::latest() const
{
    std::lock_guard<std::mutex> g(d->mutex);
    return d->latest;
}

QSize Pw::frameSize() const
{
    std::lock_guard<std::mutex> g(d->mutex);
    return d->latest.size();
}

void Pw::setFrameSink(FrameSink sink)
{
    std::lock_guard<std::mutex> g(d->mutex);
    d->frameSink = std::move(sink);
}

void Pw::watch(const QString &camera)
{
    if (camera == m_watching && (d->video || camera.isEmpty())) return;
    if (!connect()) return;
    pw_thread_loop_lock(d->loop);
    if (d->video) {
        spa_hook_remove(&d->videoListener);
        pw_stream_disconnect(d->video);
        pw_stream_destroy(d->video);
        d->video = nullptr;
    }
    d->flowed = false;
    d->width = d->height = 0;
    m_watching = camera;
    if (!camera.isEmpty()) {
        pw_properties *props = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Camera",
            PW_KEY_APP_NAME, "Zirah Camera", PW_KEY_APP_ID, "org.zirah.Camera", PW_KEY_APP_ICON_NAME, "org.zirah.Camera",
            PW_KEY_NODE_NAME, "zirah-camera", PW_KEY_NODE_DESCRIPTION, "Zirah Camera", PW_KEY_MEDIA_NAME, "Camera",
            PW_KEY_TARGET_OBJECT, camera.toUtf8().constData(), PW_KEY_NODE_DONT_RECONNECT, "true", nullptr);
        d->video = pw_stream_new(d->core, "Zirah Camera", props);
        if (d->video) {
            pw_stream_add_listener(d->video, &d->videoListener, &kVideoEvents, d.get());
            // Sizes in the order we want them. Cameras list their sizes in their own order
            // (vivid and many webcams smallest first) and PipeWire takes the first that fits, so
            // ask for 1080p, then 720p, then anything from 640×360, then anything at all; each
            // as raw pictures first (no decoding), then MJPG. At 15 pictures a second or more,
            // except in the last two (a camera that can only do less still works).
            uint8_t buffer[8192];
            spa_pod_builder b{};
            spa_pod_builder_init(&b, buffer, sizeof buffer);
            const spa_fraction defRate = SPA_FRACTION(30, 1), maxRate = SPA_FRACTION(60, 1);
            const spa_rectangle maxSize = SPA_RECTANGLE(1920, 1080);
            struct Want { spa_rectangle min, def; spa_fraction minRate; };
            const Want wants[] = {{SPA_RECTANGLE(1920, 1080), SPA_RECTANGLE(1920, 1080), SPA_FRACTION(15, 1)},
                                  {SPA_RECTANGLE(1280, 720), SPA_RECTANGLE(1280, 720), SPA_FRACTION(15, 1)},
                                  {SPA_RECTANGLE(640, 360), SPA_RECTANGLE(1280, 720), SPA_FRACTION(15, 1)},
                                  {SPA_RECTANGLE(16, 16), SPA_RECTANGLE(1280, 720), SPA_FRACTION(0, 1)}};
            const spa_pod *params[8];
            int n = 0;
            for (const Want &w : wants) {
                // 1080p and 720p exactly; the others a range up to 1080p
                const spa_rectangle top = w.min.width >= 1280 ? w.min : maxSize;
                for (const bool mjpg : {false, true}) {
                    spa_pod_frame f;
                    spa_pod_builder_push_object(&b, &f, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
                    spa_pod_builder_add(&b, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
                                        SPA_FORMAT_mediaSubtype, SPA_POD_Id(mjpg ? SPA_MEDIA_SUBTYPE_mjpg : SPA_MEDIA_SUBTYPE_raw), 0);
                    if (!mjpg)
                        spa_pod_builder_add(&b, SPA_FORMAT_VIDEO_format,
                            SPA_POD_CHOICE_ENUM_Id(16, SPA_VIDEO_FORMAT_YUY2, SPA_VIDEO_FORMAT_YUY2, SPA_VIDEO_FORMAT_NV12, SPA_VIDEO_FORMAT_I420,
                                                   SPA_VIDEO_FORMAT_UYVY, SPA_VIDEO_FORMAT_YVYU, SPA_VIDEO_FORMAT_NV21, SPA_VIDEO_FORMAT_YV12,
                                                   SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_xRGB, SPA_VIDEO_FORMAT_xBGR,
                                                   SPA_VIDEO_FORMAT_RGBA, SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_RGB, SPA_VIDEO_FORMAT_BGR), 0);
                    spa_pod_builder_add(&b, SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&w.def, &w.min, &top),
                                        SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&defRate, &w.minRate, &maxRate), 0);
                    params[n++] = static_cast<const spa_pod *>(spa_pod_builder_pop(&b, &f));
                }
            }
            if (pw_stream_connect(d->video, PW_DIRECTION_INPUT, PW_ID_ANY,
                                  pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, n) < 0) {
                pw_stream_destroy(d->video);
                d->video = nullptr;
            }
        }
    }
    pw_thread_loop_unlock(d->loop);
    {
        std::lock_guard<std::mutex> g(d->mutex);
        d->latest = QImage();
    }
    if (m_flowing) {
        m_flowing = false;
        emit flowingChanged();
    }
}

bool Pw::soundOn(const QString &microphone, SoundSink sink)
{
    if (!connect()) return false;
    soundOff();
    pw_thread_loop_lock(d->loop);
    d->soundSink = std::move(sink);
    pw_properties *props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Camera",
        PW_KEY_APP_NAME, "Zirah Camera", PW_KEY_APP_ID, "org.zirah.Camera", PW_KEY_APP_ICON_NAME, "org.zirah.Camera",
        PW_KEY_NODE_NAME, "zirah-camera-sound", PW_KEY_NODE_DESCRIPTION, "Zirah Camera", PW_KEY_MEDIA_NAME, "Filming",
        PW_KEY_NODE_LATENCY, "960/48000", nullptr);
    if (!microphone.isEmpty()) pw_properties_set(props, PW_KEY_TARGET_OBJECT, microphone.toUtf8().constData());
    d->sound = pw_stream_new(d->core, "Zirah Camera", props);
    bool ok = d->sound != nullptr;
    if (ok) {
        pw_stream_add_listener(d->sound, &d->soundListener, &kSoundEvents, d.get());
        uint8_t buffer[1024];
        spa_pod_builder b{};
        spa_pod_builder_init(&b, buffer, sizeof buffer);
        spa_audio_info_raw info{};
        info.format = SPA_AUDIO_FORMAT_F32;
        info.rate = 48000;
        info.channels = 2;
        info.position[0] = SPA_AUDIO_CHANNEL_FL;
        info.position[1] = SPA_AUDIO_CHANNEL_FR;
        const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
        ok = pw_stream_connect(d->sound, PW_DIRECTION_INPUT, PW_ID_ANY,
                               pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, 1) >= 0;
    }
    pw_thread_loop_unlock(d->loop);
    if (!ok) soundOff();
    return ok;
}

void Pw::soundOff()
{
    if (!d->loop) return;
    pw_thread_loop_lock(d->loop);
    if (d->sound) {
        spa_hook_remove(&d->soundListener);
        pw_stream_disconnect(d->sound);
        pw_stream_destroy(d->sound);
        d->sound = nullptr;
    }
    d->soundSink = nullptr;
    pw_thread_loop_unlock(d->loop);
    m_level = 0.0f;
}
}
