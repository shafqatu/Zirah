#include "capture.h"

#include "zirah-capture-v1-client-protocol.h"

#include <QGuiApplication>
#include <wayland-client.h>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <functional>
#include <mutex>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace ZirahCapture {

namespace {

// A shared-memory buffer's mapping. Images hand it out without copying, so it
// lives until the last QImage that points into it is gone, even after the
// Client itself.
struct Mapping {
    void *data = MAP_FAILED;
    size_t size = 0;
    ~Mapping()
    {
        if (data != MAP_FAILED)
            munmap(data, size);
    }
};

struct ShmBuffer {
    std::shared_ptr<Mapping> map;
    wl_buffer *buffer = nullptr;
    uint32_t width = 0, height = 0, stride = 0, format = 0;
    // Free again once no image points into it.
    bool free() const { return map.use_count() == 1; }
};

// What one frame object told us.
struct Frame {
    bool described = false;   // buffer_done (or failed) arrived
    bool finished = false;    // ready or failed arrived
    bool failed = false;
    uint32_t reason = 0;
    uint32_t format = 0, width = 0, height = 0, stride = 0;
    double scale = 1;
    QRect logical;
};

const char *reasonText(uint32_t reason)
{
    switch (reason) {
    case ZIRAH_CAPTURE_FRAME_V1_REASON_LOCKED: return "locked";
    case ZIRAH_CAPTURE_FRAME_V1_REASON_GONE: return "gone";
    case ZIRAH_CAPTURE_FRAME_V1_REASON_BUSY: return "busy";
    default: return "invalid";
    }
}

void frameBuffer(void *data, zirah_capture_frame_v1 *, uint32_t format, uint32_t width, uint32_t height,
                 uint32_t stride)
{
    auto f = static_cast<Frame *>(data);
    f->format = format;
    f->width = width;
    f->height = height;
    f->stride = stride;
}

void frameScale(void *data, zirah_capture_frame_v1 *, wl_fixed_t scale)
{
    static_cast<Frame *>(data)->scale = wl_fixed_to_double(scale);
}

void frameGeometry(void *data, zirah_capture_frame_v1 *, int32_t x, int32_t y, int32_t w, int32_t h)
{
    static_cast<Frame *>(data)->logical = QRect(x, y, w, h);
}

void frameBufferDone(void *data, zirah_capture_frame_v1 *)
{
    static_cast<Frame *>(data)->described = true;
}

void frameReady(void *data, zirah_capture_frame_v1 *, uint32_t, uint32_t, uint32_t)
{
    static_cast<Frame *>(data)->finished = true;
}

void frameFailed(void *data, zirah_capture_frame_v1 *, uint32_t reason)
{
    auto f = static_cast<Frame *>(data);
    f->failed = true;
    f->reason = reason;
    f->described = true;
    f->finished = true;
}

const zirah_capture_frame_v1_listener frameListener = {
    frameBuffer, frameScale, frameGeometry, frameBufferDone, frameReady, frameFailed,
};

// How long to wait for the compositor's answer. The plugin answers every
// frame inside the request itself (it never waits for a screen refresh,
// damage or other clients), so no answer means a hung compositor, and a dead
// one is noticed at once (the connection breaks). What can take long is the
// drawing: a capture repaints the whole area, while the screen only repaints
// what changed. With software rendering under emulation that is slow:
// llvmpipe on one thread under QEMU TCG measured about 0.8 s per full-screen
// layer at 1920x1080 (40x native, same CPU type; x86-64 on arm64 is slower
// still), so a desktop with several full-screen layers can take well over 10 s.
// Better a slow picture than none.
constexpr int TimeoutMs = 60000;

// One round of libwayland's multi-threaded reading for one queue (Qt's event
// thread reads the same socket for its own queue): wait up to timeoutMs for
// data, read it, dispatch whatever landed on that queue.
// (wl_display_dispatch_queue_timeout would do this, but only from 1.24.)
bool dispatchOnce(wl_display *display, wl_event_queue *queue, int timeoutMs)
{
    while (wl_display_prepare_read_queue(display, queue) != 0) {
        if (wl_display_dispatch_queue_pending(display, queue) < 0)
            return false;
    }
    while (wl_display_flush(display) < 0) {
        if (errno != EAGAIN) {
            wl_display_cancel_read(display);
            return false;
        }
        pollfd out{wl_display_get_fd(display), POLLOUT, 0};
        poll(&out, 1, timeoutMs);
    }
    pollfd in{wl_display_get_fd(display), POLLIN, 0};
    const int ready = poll(&in, 1, timeoutMs);
    if (ready > 0) {
        if (wl_display_read_events(display) < 0)
            return false;
    } else {
        wl_display_cancel_read(display);
        if (ready < 0 && errno != EINTR)
            return false;
    }
    return wl_display_dispatch_queue_pending(display, queue) >= 0;
}

// Dispatch a queue until done() or the deadline. Returns "" or an error.
QString waitOn(wl_display *display, wl_event_queue *queue, const std::function<bool()> &done)
{
    timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
    while (!done()) {
        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const long long elapsed = (now.tv_sec - start.tv_sec) * 1000LL + (now.tv_nsec - start.tv_nsec) / 1000000LL;
        if (elapsed >= TimeoutMs)
            return QStringLiteral("timeout");
        if (!dispatchOnce(display, queue, int(TimeoutMs - elapsed)))
            return QStringLiteral("connection");
    }
    return {};
}

// wl_display_roundtrip_queue, but giving up after TimeoutMs, so a stuck
// compositor can't hang a Client's constructor or an output lookup forever.
QString timedRoundtrip(wl_display *display, wl_event_queue *queue)
{
    bool done = false;
    static const wl_callback_listener listener = {
        [](void *data, wl_callback *, uint32_t) { *static_cast<bool *>(data) = true; },
    };
    auto wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wl_callback *callback = wl_display_sync(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    wl_callback_add_listener(callback, &listener, &done);
    const QString error = waitOn(display, queue, [&] { return done; });
    wl_callback_destroy(callback);
    return error;
}

// The screens, by name, for captureOutput. One registry for the whole process
// on its own event queue, and nothing in it is ever freed: binding wl_output
// gives this process more output objects, and the compositor then names them
// in wl_surface.enter/leave events for Qt's own windows. Such events may sit
// in Qt's queue for a while; had the proxy been destroyed meanwhile, Qt would
// get a null output and crash (it did, when the recorder stopped). So each
// output is bound once, kept with its listener data for as long as the
// process runs, and only marked gone when its global goes.
class OutputRegistry
{
public:
    // Made on first use and never destroyed (see above), for Qt's display.
    static OutputRegistry *get(wl_display *display)
    {
        static OutputRegistry *registry = new OutputRegistry(display);
        return registry->display == display ? registry : nullptr;
    }

    // The output named so (QScreen::name()), or null. Safe from any thread.
    wl_output *find(const QString &name)
    {
        std::lock_guard<std::mutex> lock(mutex);
        // Take in what has already arrived (a screen removed or renamed).
        wl_display_dispatch_queue_pending(display, queue);
        if (wl_output *output = lookup(name))
            return output;
        // A screen added since: one trip for its global, one for its name.
        if (timedRoundtrip(display, queue).isEmpty())
            timedRoundtrip(display, queue);
        return lookup(name);
    }

private:
    struct Output {
        uint32_t globalName = 0;
        wl_output *output = nullptr;
        QString name;
        bool gone = false;
    };

    wl_display *display;
    wl_event_queue *queue;
    std::mutex mutex;
    std::vector<Output *> outputs;   // never freed, see above

    explicit OutputRegistry(wl_display *display) : display(display)
    {
        queue = wl_display_create_queue(display);
        auto wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
        wl_registry *registry = wl_display_get_registry(wrapper);
        wl_proxy_wrapper_destroy(wrapper);
        wl_registry_add_listener(registry, &registryListener, this);
        std::lock_guard<std::mutex> lock(mutex);
        if (timedRoundtrip(display, queue).isEmpty())
            timedRoundtrip(display, queue);
    }

    wl_output *lookup(const QString &name) const
    {
        for (const Output *o : outputs) {
            if (!o->gone && o->name == name)
                return o->output;
        }
        return nullptr;
    }

    static void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
    {
        // Version 4 is the first that names the output (as QScreen::name() does).
        if (strcmp(interface, wl_output_interface.name) != 0 || version < 4)
            return;
        auto self = static_cast<OutputRegistry *>(data);
        auto out = new Output;
        out->globalName = name;
        out->output = static_cast<wl_output *>(wl_registry_bind(registry, name, &wl_output_interface, 4));
        wl_output_add_listener(out->output, &outputListener, out);
        self->outputs.push_back(out);
    }

    static void globalRemove(void *data, wl_registry *, uint32_t name)
    {
        for (Output *o : static_cast<OutputRegistry *>(data)->outputs) {
            if (o->globalName == name)
                o->gone = true;   // kept, not released: see above
        }
    }

    static void outputName(void *data, wl_output *, const char *name)
    {
        static_cast<Output *>(data)->name = QString::fromUtf8(name);
    }
    static void outputGeometry(void *, wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *,
                               const char *, int32_t) {}
    static void outputMode(void *, wl_output *, uint32_t, int32_t, int32_t, int32_t) {}
    static void outputDone(void *, wl_output *) {}
    static void outputScale(void *, wl_output *, int32_t) {}
    static void outputDescription(void *, wl_output *, const char *) {}

    static constexpr wl_registry_listener registryListener = {global, globalRemove};
    static constexpr wl_output_listener outputListener = {
        outputGeometry, outputMode, outputDone, outputScale, outputName, outputDescription,
    };
};


} // namespace

struct Client::Private {
    wl_display *display = nullptr;
    wl_event_queue *queue = nullptr;
    wl_display *wrapper = nullptr;   // the display, with our queue
    wl_registry *registry = nullptr;
    zirah_capture_manager_v1 *manager = nullptr;
    wl_shm *shm = nullptr;
    std::vector<ShmBuffer> buffers;
    QString startError;   // why the constructor's round trip failed, if it did

    static void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t)
    {
        auto d = static_cast<Private *>(data);
        if (!strcmp(interface, zirah_capture_manager_v1_interface.name) && !d->manager) {
            d->manager = static_cast<zirah_capture_manager_v1 *>(
                wl_registry_bind(registry, name, &zirah_capture_manager_v1_interface, 1));
        } else if (!strcmp(interface, wl_shm_interface.name) && !d->shm) {
            d->shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
        }
        // Outputs come from the process-wide OutputRegistry, never from here:
        // a Client's objects go away with it, and nothing the compositor sends
        // to Qt's windows may name them.
    }

    static void globalRemove(void *, wl_registry *, uint32_t) {}

    static constexpr wl_registry_listener registryListener = {global, globalRemove};

    bool broken() const { return !display || wl_display_get_error(display) != 0; }

    QString waitFor(const std::function<bool()> &done) { return waitOn(display, queue, done); }
    QString roundtrip() { return timedRoundtrip(display, queue); }

    // A buffer for this size, reusing one no image holds any more.
    ShmBuffer *bufferFor(const Frame &f)
    {
        // Drop free buffers of another size (the area changed).
        for (auto it = buffers.begin(); it != buffers.end();) {
            const bool sameSize = it->width == f.width && it->height == f.height && it->stride == f.stride &&
                                  it->format == f.format;
            if (it->free() && !sameSize) {
                wl_buffer_destroy(it->buffer);
                it = buffers.erase(it);
            } else {
                ++it;
            }
        }
        for (auto &b : buffers) {
            if (b.free() && b.width == f.width && b.height == f.height && b.stride == f.stride &&
                b.format == f.format)
                return &b;
        }

        const size_t size = size_t(f.stride) * f.height;
        int fd = memfd_create("zirah-capture", MFD_CLOEXEC | MFD_ALLOW_SEALING);
        if (fd < 0)
            return nullptr;
        if (ftruncate(fd, off_t(size)) < 0) {
            close(fd);
            return nullptr;
        }
        // The compositor can't have the file shrunk under it mid-copy.
        fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_SEAL);
        auto map = std::make_shared<Mapping>();
        map->size = size;
        map->data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map->data == MAP_FAILED) {
            close(fd);
            return nullptr;
        }
        wl_shm_pool *pool = wl_shm_create_pool(shm, fd, int32_t(size));
        wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, int32_t(f.width), int32_t(f.height),
                                                      int32_t(f.stride), f.format);
        wl_shm_pool_destroy(pool);
        close(fd);

        buffers.push_back(ShmBuffer{map, buffer, f.width, f.height, f.stride, f.format});
        return &buffers.back();
    }

    void forget(ShmBuffer *b)
    {
        for (auto it = buffers.begin(); it != buffers.end(); ++it) {
            if (&*it == b) {
                wl_buffer_destroy(it->buffer);
                buffers.erase(it);
                return;
            }
        }
    }

    Shot capture(const std::function<zirah_capture_frame_v1 *()> &make)
    {
        Shot shot;
        if (!manager || !shm) {
            shot.error = startError.isEmpty() ? QStringLiteral("unavailable") : startError;
            return shot;
        }
        if (broken()) {
            shot.error = QStringLiteral("connection");
            return shot;
        }

        Frame f;
        zirah_capture_frame_v1 *frame = make();
        zirah_capture_frame_v1_add_listener(frame, &frameListener, &f);
        wl_display_flush(display);

        QString error = waitFor([&] { return f.described; });
        if (error == QLatin1String("timeout"))
            qWarning("zirah-capture: no answer from the compositor in %d s (waiting for the frame's size)",
                     TimeoutMs / 1000);
        if (error.isEmpty() && f.failed)
            error = QString::fromLatin1(reasonText(f.reason));
        if (error.isEmpty() && (f.format != WL_SHM_FORMAT_ARGB8888 || f.width == 0 || f.height == 0 ||
                                f.stride < f.width * 4 || f.stride % 4 || size_t(f.stride) * f.height > (1u << 30)))
            error = QStringLiteral("invalid");

        ShmBuffer *buffer = nullptr;
        if (error.isEmpty()) {
            buffer = bufferFor(f);
            if (!buffer)
                error = QStringLiteral("memory");
        }
        if (error.isEmpty()) {
            zirah_capture_frame_v1_copy(frame, buffer->buffer);
            wl_display_flush(display);
            error = waitFor([&] { return f.finished; });
            if (error == QLatin1String("timeout"))
                qWarning("zirah-capture: no answer from the compositor in %d s (waiting for a %ux%u copy; "
                         "Wayfire's log says how long it took if it was only slow)",
                         TimeoutMs / 1000, f.width, f.height);
            if (error.isEmpty() && f.failed)
                error = QString::fromLatin1(reasonText(f.reason));
            // Without an answer we can't know the compositor is done with it.
            if (error == QLatin1String("timeout")) {
                forget(buffer);
                buffer = nullptr;
            }
        }
        zirah_capture_frame_v1_destroy(frame);
        wl_display_flush(display);

        shot.scale = f.scale > 0 ? f.scale : 1;
        shot.logical = f.logical;
        if (!error.isEmpty()) {
            shot.error = error;
            return shot;
        }

        // The image points straight into the shared memory and keeps it
        // mapped; the buffer is reused once the image is gone.
        auto keep = new std::shared_ptr<Mapping>(buffer->map);
        shot.image = QImage(static_cast<uchar *>(buffer->map->data), int(f.width), int(f.height), int(f.stride),
                            QImage::Format_ARGB32_Premultiplied,
                            [](void *p) { delete static_cast<std::shared_ptr<Mapping> *>(p); }, keep);
        shot.image.setDevicePixelRatio(shot.scale);
        return shot;
    }
};

Client::Client() : d(std::make_unique<Private>())
{
    auto app = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    d->display = app ? app->display() : nullptr;
    if (!d->display)
        return;

    // Our own queue: our calls dispatch only our events, from any thread,
    // and Qt's dispatching never runs our callbacks.
    d->queue = wl_display_create_queue(d->display);
    d->wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(d->display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(d->wrapper), d->queue);
    d->registry = wl_display_get_registry(d->wrapper);
    wl_registry_add_listener(d->registry, &Private::registryListener, d.get());
    d->startError = d->roundtrip();
    if (d->startError == QLatin1String("timeout"))
        qWarning("zirah-capture: no answer from the compositor in %d s (waiting for its globals)", TimeoutMs / 1000);

    // The compositor can't look inside an installed capture program (it isn't
    // dumpable), so the program looks at itself: code from outside /usr
    // means someone else's code is in here, and then it reads nothing.
    if (d->manager) {
        const QString foreign = foreignCode();
        if (!foreign.isEmpty()) {
            qWarning("zirah-capture: not reading the screen: code is loaded from %s", qPrintable(foreign));
            zirah_capture_manager_v1_destroy(d->manager);
            d->manager = nullptr;
            d->startError = QStringLiteral("unavailable");
        }
    }
}

Client::~Client()
{
    if (!d->display)
        return;
    for (auto &b : d->buffers)
        wl_buffer_destroy(b.buffer);
    d->buffers.clear();
    // Nothing of a Client is named in events for other queues (frames,
    // buffers, the manager and wl_shm only get their own), so all of it can
    // go. Outputs live in the process-wide OutputRegistry and are never freed.
    if (d->manager)
        zirah_capture_manager_v1_destroy(d->manager);
    if (d->shm)
        wl_shm_destroy(d->shm);
    if (d->registry)
        wl_registry_destroy(d->registry);
    if (d->wrapper)
        wl_proxy_wrapper_destroy(d->wrapper);
    wl_display_flush(d->display);
    if (d->queue)
        wl_event_queue_destroy(d->queue);
}

bool Client::available() const
{
    return d->manager && d->shm && !d->broken();
}

void Client::setLabel(const QString &label)
{
    if (!d->manager || d->broken())
        return;
    zirah_capture_manager_v1_set_label(d->manager, label.toUtf8().constData());
    wl_display_flush(d->display);
}

Shot Client::captureOutput(const QString &outputName, int flags)
{
    Shot shot;
    if (!d->manager || d->broken()) {
        shot.error = d->manager ? QStringLiteral("connection")
                     : d->startError.isEmpty() ? QStringLiteral("unavailable") : d->startError;
        return shot;
    }
    OutputRegistry *outputs = OutputRegistry::get(d->display);
    wl_output *output = outputs ? outputs->find(outputName) : nullptr;
    if (!output) {
        shot.error = QStringLiteral("gone");
        return shot;
    }
    return d->capture([&] { return zirah_capture_manager_v1_capture_output(d->manager, output, uint32_t(flags)); });
}

Shot Client::captureRegion(const QRect &r, int flags)
{
    if (r.isEmpty()) {
        Shot shot;
        shot.error = QStringLiteral("invalid");
        return shot;
    }
    return d->capture([&] {
        return zirah_capture_manager_v1_capture_region(d->manager, r.x(), r.y(), r.width(), r.height(),
                                                         uint32_t(flags));
    });
}

Shot Client::captureView(quint32 viewId, int flags)
{
    return d->capture([&] { return zirah_capture_manager_v1_capture_view(d->manager, viewId, uint32_t(flags)); });
}

} // namespace ZirahCapture
