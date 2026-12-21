#include "capture.h"

#include "basics.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/pod/builder.h>

#include <QMetaObject>
#include <QPointer>

#include <cerrno>
#include <mutex>
#include <vector>

namespace Rec
{
namespace
{
void initPipeWire()
{
    static std::once_flag once;
    std::call_once(once, [] { pw_init(nullptr, nullptr); });
}
}

struct Capture::Impl
{
    Capture *q = nullptr;
    pw_thread_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    spa_hook coreListener{};
    pw_registry *registry = nullptr;
    spa_hook registryListener{};

    struct In
    {
        Impl *d = nullptr;
        int index = 0;
        pw_stream *stream = nullptr;
        spa_hook listener{};
        CaptureInput cfg;
        std::atomic<float> gain{1.0f};
        uint32_t targetId = SPA_ID_INVALID;   // the source's node, to notice it going away
        bool connected = false;
    } in[2];
    int count = 0;
    int channels = 1;
    Sink sink;
    std::vector<float> fifo;   // the computer's sound waiting for the microphone's (two inputs)
    std::vector<float> mix;
    // Listening in headphones: a playback stream and what waits for it
    pw_stream *out = nullptr;
    spa_hook outListener{};
    std::vector<float> ring;
    bool stopping = false;
    bool lostSent = false;
    bool flowed = false;

    // ---- on PipeWire's thread ----
    void report(const QString &why)
    {
        if (lostSent || stopping) return;
        lostSent = true;
        QMetaObject::invokeMethod(q, [q = q, why] { emit q->lost(why); }, Qt::QueuedConnection);
    }

    void take(int i, const float *x, int frames)
    {
        const size_t n = size_t(frames) * channels;
        const float g = in[i].gain.load();
        if (count == 1) {
            mix.resize(n);
            for (size_t k = 0; k < n; ++k) mix[k] = x[k] * g;
            deliver(frames);
            return;
        }
        if (i == 1) {
            // The computer's sound waits for the microphone's; never more than half a second
            for (size_t k = 0; k < n; ++k) fifo.push_back(x[k] * g);
            const size_t cap = size_t(kRate / 2) * channels;
            if (fifo.size() > cap) fifo.erase(fifo.begin(), fifo.begin() + qsizetype(fifo.size() - cap));
            return;
        }
        mix.resize(n);
        const size_t use = std::min(fifo.size(), n);
        for (size_t k = 0; k < n; ++k) mix[k] = x[k] * g + (k < use ? fifo[k] : 0.0f);
        fifo.erase(fifo.begin(), fifo.begin() + qsizetype(use));
        // Clocks that run a little apart: what piles up beyond 100 ms is let go
        const size_t most = size_t(kRate / 10) * channels;
        if (fifo.size() > most) fifo.erase(fifo.begin(), fifo.begin() + qsizetype(fifo.size() - most / 2));
        deliver(frames);
    }

    void deliver(int frames)
    {
        if (out) {
            ring.insert(ring.end(), mix.begin(), mix.begin() + qsizetype(size_t(frames) * channels));
            const size_t cap = size_t(kRate / 5) * channels;
            if (ring.size() > cap) ring.erase(ring.begin(), ring.begin() + qsizetype(ring.size() - cap));
        }
        if (!flowed) {
            flowed = true;
            QMetaObject::invokeMethod(q, [q = q] { emit q->flowing(); }, Qt::QueuedConnection);
        }
        if (sink) sink(mix.data(), frames);
    }

    static void onProcess(void *data)
    {
        auto *in = static_cast<In *>(data);
        Impl *d = in->d;
        pw_buffer *b = pw_stream_dequeue_buffer(in->stream);
        if (!b) return;
        spa_buffer *buf = b->buffer;
        if (buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk) {
            const spa_data &sd = buf->datas[0];
            const uint32_t offset = std::min(sd.chunk->offset, sd.maxsize);
            const uint32_t size = std::min(sd.chunk->size, sd.maxsize - offset);
            const int frames = int(size / (sizeof(float) * uint32_t(d->channels)));
            if (frames > 0) d->take(in->index, reinterpret_cast<const float *>(static_cast<const uint8_t *>(sd.data) + offset), frames);
        }
        pw_stream_queue_buffer(in->stream, b);
    }

    static void onPlay(void *data)
    {
        auto *d = static_cast<Impl *>(data);
        pw_buffer *b = pw_stream_dequeue_buffer(d->out);
        if (!b) return;
        spa_buffer *buf = b->buffer;
        if (buf->n_datas > 0 && buf->datas[0].data) {
            spa_data &sd = buf->datas[0];
            const uint32_t stride = sizeof(float) * uint32_t(d->channels);
            uint32_t n = sd.maxsize / stride;
            if (b->requested) n = std::min<uint32_t>(n, uint32_t(b->requested));
            auto *dst = static_cast<float *>(sd.data);
            const size_t have = std::min(d->ring.size(), size_t(n) * d->channels);
            std::copy(d->ring.begin(), d->ring.begin() + qsizetype(have), dst);
            std::fill(dst + have, dst + size_t(n) * d->channels, 0.0f);
            d->ring.erase(d->ring.begin(), d->ring.begin() + qsizetype(have));
            sd.chunk->offset = 0;
            sd.chunk->stride = int32_t(stride);
            sd.chunk->size = n * stride;
        }
        pw_stream_queue_buffer(d->out, b);
    }

    static void onState(void *data, pw_stream_state, pw_stream_state state, const char *error)
    {
        auto *in = static_cast<In *>(data);
        Impl *d = in->d;
        if (state == PW_STREAM_STATE_PAUSED || state == PW_STREAM_STATE_STREAMING) in->connected = true;
        if (state == PW_STREAM_STATE_ERROR)
            d->report(error && *error ? QObject::tr("The sound source stopped (%1).").arg(QString::fromUtf8(error))
                                      : QObject::tr("The sound source went away."));
        else if (state == PW_STREAM_STATE_UNCONNECTED && in->connected)
            d->report(QObject::tr("The sound source went away."));
    }

    static void onGlobal(void *data, uint32_t id, uint32_t, const char *type, uint32_t, const spa_dict *props)
    {
        auto *d = static_cast<Impl *>(data);
        if (!props || qstrcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;
        const char *name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
        if (!name) return;
        for (int i = 0; i < d->count; ++i)
            if (!d->in[i].cfg.target.isEmpty() && d->in[i].targetId == SPA_ID_INVALID && d->in[i].cfg.target == QString::fromUtf8(name))
                d->in[i].targetId = id;
    }

    static void onGlobalRemove(void *data, uint32_t id)
    {
        auto *d = static_cast<Impl *>(data);
        for (int i = 0; i < d->count; ++i)
            if (d->in[i].targetId == id) {
                d->in[i].targetId = SPA_ID_INVALID;
                d->report(QObject::tr("The sound source went away."));
            }
    }

    static void onCoreError(void *data, uint32_t id, int, int res, const char *)
    {
        auto *d = static_cast<Impl *>(data);
        if (id == PW_ID_CORE && res == -EPIPE) d->report(QObject::tr("PipeWire stopped."));
    }
};

namespace
{
const pw_stream_events kStreamEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .state_changed = &Capture::Impl::onState,
    .process = &Capture::Impl::onProcess,
};
const pw_stream_events kPlayEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .process = &Capture::Impl::onPlay,
};
const pw_registry_events kRegistryEvents = {
    .version = PW_VERSION_REGISTRY_EVENTS,
    .global = &Capture::Impl::onGlobal,
    .global_remove = &Capture::Impl::onGlobalRemove,
};
const pw_core_events kCoreEvents = {
    .version = PW_VERSION_CORE_EVENTS,
    .error = &Capture::Impl::onCoreError,
};
}

Capture::Capture(QObject *parent) : QObject(parent), d(std::make_unique<Impl>())
{
    d->q = this;
}

Capture::~Capture()
{
    stop();
}

bool Capture::available()
{
    initPipeWire();
    pw_loop *l = pw_loop_new(nullptr);
    if (!l) return false;
    pw_context *c = pw_context_new(l, nullptr, 0);
    pw_core *core = c ? pw_context_connect(c, nullptr, 0) : nullptr;
    const bool ok = core != nullptr;
    if (core) pw_core_disconnect(core);
    if (c) pw_context_destroy(c);
    pw_loop_destroy(l);
    return ok;
}

bool Capture::running() const
{
    return d->loop != nullptr;
}

bool Capture::start(const QList<CaptureInput> &inputs, int channels, Sink sink, QString *error)
{
    stop();
    auto fail = [this, error](const QString &why) {
        stop();
        if (error) *error = why;
        return false;
    };
    if (inputs.isEmpty() || inputs.size() > 2) return fail(tr("Choose what to record."));
    initPipeWire();
    d->count = int(inputs.size());
    d->channels = std::clamp(channels, 1, 2);
    d->sink = std::move(sink);
    d->stopping = d->lostSent = d->flowed = false;
    d->fifo.clear();
    d->loop = pw_thread_loop_new("zirah-recorder", nullptr);
    d->context = d->loop ? pw_context_new(pw_thread_loop_get_loop(d->loop), nullptr, 0) : nullptr;
    if (!d->context) return fail(tr("PipeWire couldn't be started."));
    // Connected before the loop runs, so nothing needs the loop's lock yet
    d->core = pw_context_connect(d->context, nullptr, 0);
    if (!d->core) return fail(tr("PipeWire isn't running, so there's no sound to record."));
    pw_core_add_listener(d->core, &d->coreListener, &kCoreEvents, d.get());
    d->registry = pw_core_get_registry(d->core, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(d->registry, &d->registryListener, &kRegistryEvents, d.get());

    for (int i = 0; i < d->count; ++i) {
        Impl::In &in = d->in[i];
        in.d = d.get();
        in.index = i;
        in.cfg = inputs[i];
        in.gain = inputs[i].gain;
        in.targetId = SPA_ID_INVALID;
        in.connected = false;
        // Named so the top bar's microphone light says who listens
        pw_properties *props = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Production",
            PW_KEY_APP_NAME, "Zirah Recorder", PW_KEY_APP_ID, "org.zirah.Recorder", PW_KEY_APP_ICON_NAME, "org.zirah.Recorder",
            PW_KEY_NODE_NAME, in.cfg.monitor ? "zirah-recorder-sound" : "zirah-recorder",
            PW_KEY_NODE_DESCRIPTION, "Zirah Recorder",
            PW_KEY_MEDIA_NAME, in.cfg.monitor ? "Recording the computer's sound" : "Recording",
            PW_KEY_NODE_LATENCY, "1024/48000", nullptr);
        if (in.cfg.monitor) pw_properties_set(props, PW_KEY_STREAM_CAPTURE_SINK, "true");
        if (!in.cfg.target.isEmpty()) {
            pw_properties_set(props, PW_KEY_TARGET_OBJECT, in.cfg.target.toUtf8().constData());
            // Not moved to another microphone when this one goes: the recording stops instead
            pw_properties_set(props, PW_KEY_NODE_DONT_RECONNECT, "true");
        }
        in.stream = pw_stream_new(d->core, "Zirah Recorder", props);
        if (!in.stream) return fail(tr("PipeWire wouldn't open a recording stream."));
        pw_stream_add_listener(in.stream, &in.listener, &kStreamEvents, &in);

        uint8_t buffer[1024];
        spa_pod_builder b{};
        spa_pod_builder_init(&b, buffer, sizeof buffer);
        spa_audio_info_raw info{};
        info.format = SPA_AUDIO_FORMAT_F32;
        info.rate = kRate;
        info.channels = uint32_t(d->channels);
        if (d->channels == 1) {
            info.position[0] = SPA_AUDIO_CHANNEL_MONO;
        } else {
            info.position[0] = SPA_AUDIO_CHANNEL_FL;
            info.position[1] = SPA_AUDIO_CHANNEL_FR;
        }
        const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
        const int rc = pw_stream_connect(in.stream, PW_DIRECTION_INPUT, PW_ID_ANY,
                                         pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, 1);
        if (rc < 0) return fail(tr("PipeWire wouldn't connect the recording stream."));
    }
    if (pw_thread_loop_start(d->loop) < 0) return fail(tr("PipeWire's thread didn't start."));
    return true;
}

void Capture::setActive(bool on)
{
    if (!d->loop) return;
    pw_thread_loop_lock(d->loop);
    for (int i = 0; i < d->count; ++i)
        if (d->in[i].stream) pw_stream_set_active(d->in[i].stream, on);
    d->fifo.clear();
    pw_thread_loop_unlock(d->loop);
}

void Capture::setMonitor(bool on)
{
    if (!d->loop) return;
    pw_thread_loop_lock(d->loop);
    if (on && !d->out) {
        pw_properties *props = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Production",
            PW_KEY_APP_NAME, "Zirah Recorder", PW_KEY_APP_ID, "org.zirah.Recorder", PW_KEY_NODE_NAME, "zirah-recorder-monitor",
            PW_KEY_MEDIA_NAME, "Listening while recording", PW_KEY_NODE_LATENCY, "1024/48000", nullptr);
        d->out = pw_stream_new(d->core, "Zirah Recorder", props);
        if (d->out) {
            pw_stream_add_listener(d->out, &d->outListener, &kPlayEvents, d.get());
            uint8_t buffer[1024];
            spa_pod_builder b{};
            spa_pod_builder_init(&b, buffer, sizeof buffer);
            spa_audio_info_raw info{};
            info.format = SPA_AUDIO_FORMAT_F32;
            info.rate = kRate;
            info.channels = uint32_t(d->channels);
            if (d->channels == 1) {
                info.position[0] = SPA_AUDIO_CHANNEL_MONO;
            } else {
                info.position[0] = SPA_AUDIO_CHANNEL_FL;
                info.position[1] = SPA_AUDIO_CHANNEL_FR;
            }
            const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
            pw_stream_connect(d->out, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                              pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, 1);
        }
    } else if (!on && d->out) {
        spa_hook_remove(&d->outListener);
        pw_stream_disconnect(d->out);
        pw_stream_destroy(d->out);
        d->out = nullptr;
        d->ring.clear();
    }
    pw_thread_loop_unlock(d->loop);
}

void Capture::setGain(int input, float gain)
{
    if (input >= 0 && input < 2) d->in[input].gain = gain;
}

void Capture::stop()
{
    if (!d->loop) {
        d->context = nullptr;
        return;
    }
    pw_thread_loop_lock(d->loop);
    d->stopping = true;
    for (int i = 0; i < d->count; ++i) {
        Impl::In &in = d->in[i];
        if (!in.stream) continue;
        spa_hook_remove(&in.listener);
        pw_stream_disconnect(in.stream);
        pw_stream_destroy(in.stream);
        in.stream = nullptr;
    }
    if (d->out) {
        spa_hook_remove(&d->outListener);
        pw_stream_disconnect(d->out);
        pw_stream_destroy(d->out);
        d->out = nullptr;
        d->ring.clear();
    }
    if (d->registry) {
        spa_hook_remove(&d->registryListener);
        pw_proxy_destroy(reinterpret_cast<pw_proxy *>(d->registry));
        d->registry = nullptr;
    }
    if (d->core) spa_hook_remove(&d->coreListener);
    pw_thread_loop_unlock(d->loop);
    pw_thread_loop_stop(d->loop);
    if (d->core) pw_core_disconnect(d->core);
    if (d->context) pw_context_destroy(d->context);
    pw_thread_loop_destroy(d->loop);
    d->core = nullptr;
    d->context = nullptr;
    d->loop = nullptr;
    d->count = 0;
    d->sink = nullptr;
    d->fifo.clear();
}
}
