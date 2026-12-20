#include "clipper.h"

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QtConcurrent>
#include <QtGui/qguiapplication_platform.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include <wayland-client.h>

namespace
{
// ---- the keyboard: whether it's here, and the number it came with -----------------------------
void keymap(void *, wl_keyboard *, uint32_t, int32_t fd, uint32_t) { ::close(fd); }
void enter(void *data, wl_keyboard *, uint32_t serial, wl_surface *, wl_array *) { static_cast<Clipper *>(data)->entered(serial); }
void leave(void *data, wl_keyboard *, uint32_t, wl_surface *) { static_cast<Clipper *>(data)->left(); }
void key(void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t) {}
void modifiers(void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
void repeatInfo(void *, wl_keyboard *, int32_t, int32_t) {}
const wl_keyboard_listener keyboardListener = {keymap, enter, leave, key, modifiers, repeatInfo};

// ---- the clipboard ----------------------------------------------------------------------------
// What others copy is told to this device too. Their offers are let go of when
// the next one comes. One from a drag is left alone: letting go of it would
// cancel a drag that Qt is taking care of.
void dataOffer(void *, wl_data_device *, wl_data_offer *) {}
void dragEnter(void *, wl_data_device *, uint32_t, wl_surface *, wl_fixed_t, wl_fixed_t, wl_data_offer *) {}
void dragLeave(void *, wl_data_device *) {}
void dragMotion(void *, wl_data_device *, uint32_t, wl_fixed_t, wl_fixed_t) {}
void dragDrop(void *, wl_data_device *) {}
void selection(void *data, wl_data_device *, wl_data_offer *offer) { static_cast<Clipper *>(data)->selectionIs(offer); }
const wl_data_device_listener deviceListener = {dataOffer, dragEnter, dragLeave, dragMotion, dragDrop, selection};

void sourceTarget(void *, wl_data_source *, const char *) {}
void sourceSend(void *data, wl_data_source *source, const char *, int32_t fd) { static_cast<Clipper *>(data)->send(source, fd); }
void sourceCancelled(void *data, wl_data_source *source) { static_cast<Clipper *>(data)->cancelled(source); }
void sourceDropped(void *, wl_data_source *) {}
void sourceFinished(void *, wl_data_source *) {}
void sourceAction(void *, wl_data_source *, uint32_t) {}
const wl_data_source_listener sourceListener = {sourceTarget, sourceSend, sourceCancelled, sourceDropped, sourceFinished, sourceAction};

void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    auto **manager = static_cast<wl_data_device_manager **>(data);
    if (!*manager && !strcmp(interface, wl_data_device_manager_interface.name))
        *manager = static_cast<wl_data_device_manager *>(wl_registry_bind(registry, name, &wl_data_device_manager_interface, std::min(version, 3u)));
}
void globalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registryListener = {global, globalRemove};

QNativeInterface::QWaylandApplication *wayland()
{
    return qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
}
}

Clipper::Clipper(QObject *parent) : QObject(parent) { connectTo(); }

Clipper::~Clipper()
{
    if (m_source) wl_data_source_destroy(m_source);
    if (m_offer) wl_data_offer_destroy(m_offer);
    if (m_device) wl_data_device_destroy(m_device);
    if (m_manager) wl_data_device_manager_destroy(m_manager);
    if (m_keyboard) wl_keyboard_destroy(m_keyboard);
}

void Clipper::connectTo()
{
    auto *w = wayland();
    if (!w || !w->display() || !w->seat()) return;
    // The list of what the compositor has is read on a queue of its own, so
    // waiting for it doesn't run anything of Qt's
    wl_event_queue *queue = wl_display_create_queue(w->display());
    auto *display = static_cast<wl_display *>(wl_proxy_create_wrapper(w->display()));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(display), queue);
    wl_registry *registry = wl_display_get_registry(display);
    wl_proxy_wrapper_destroy(display);
    wl_registry_add_listener(registry, &registryListener, &m_manager);
    wl_display_roundtrip_queue(w->display(), queue);
    wl_registry_destroy(registry);
    if (m_manager) wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_manager), nullptr);   // from here on with Qt's own events
    wl_event_queue_destroy(queue);
    if (!m_manager) return;

    m_keyboard = wl_seat_get_keyboard(w->seat());
    wl_keyboard_add_listener(m_keyboard, &keyboardListener, this);
    m_device = wl_data_device_manager_get_data_device(m_manager, w->seat());
    wl_data_device_add_listener(m_device, &deviceListener, this);
    // An app that stops reading half-way mustn't end this one
    struct sigaction now {};
    if (::sigaction(SIGPIPE, nullptr, &now) == 0 && now.sa_handler == SIG_DFL) ::signal(SIGPIPE, SIG_IGN);
}

bool Clipper::copy(const QImage &image)
{
    if (image.isNull()) return false;
    if (!m_device) {   // (not Wayland: tests)
        QGuiApplication::clipboard()->setImage(image);
        return true;
    }
    // The newer of the keyboard's number and the last key's or click's. They
    // count up and may run over, hence the difference.
    uint32_t serial = m_entered;
    const uint32_t last = wayland()->lastInputSerial();
    if (last && (!serial || int32_t(last - serial) > 0)) serial = last;
    if (!serial) {
        qWarning("ferrix-screenshot: the keyboard never came, so the picture isn't on the clipboard");
        return false;
    }
    m_png = QtConcurrent::run([image] {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return png;
    });
    wl_data_source *source = wl_data_device_manager_create_data_source(m_manager);
    wl_data_source_add_listener(source, &sourceListener, this);
    wl_data_source_offer(source, "image/png");
    wl_data_device_set_selection(m_device, source, serial);
    wl_display_flush(wayland()->display());
    m_source = source;   // (the one before goes when the compositor says it's let go of it: cancelled())
    return true;
}

void Clipper::selectionIs(wl_data_offer *offer)
{
    if (m_offer) wl_data_offer_destroy(m_offer);
    m_offer = offer;
}

void Clipper::send(wl_data_source *source, int fd)
{
    if (source != m_source) {
        ::close(fd);
        return;
    }
    // A big picture to a slow app mustn't hold this one up
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    (void)QtConcurrent::run([fd, made = m_png] {
        const QByteArray png = made.result();
        for (qsizetype done = 0; done < png.size();) {
            const ssize_t n = ::write(fd, png.constData() + done, size_t(png.size() - done));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            done += n;
        }
        ::close(fd);
    });
}

void Clipper::cancelled(wl_data_source *source)
{
    wl_data_source_destroy(source);
    if (source != m_source) return;
    m_source = nullptr;
    m_png = {};
}
