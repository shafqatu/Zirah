#include "screen.h"

#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"

#include <linux/input-event-codes.h>
#include <wayland-client.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace zrd
{
namespace
{
void onGlobal(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    static_cast<Screen *>(data)->global(registry, name, interface, version);
}
void onGlobalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener kRegistry{onGlobal, onGlobalRemove};

void onGeometry(void *data, wl_output *o, int32_t x, int32_t y, int32_t, int32_t, int32_t, const char *, const char *, int32_t)
{
    static_cast<Screen *>(data)->outputGeometry(o, x, y);
}
void onMode(void *data, wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t) { static_cast<Screen *>(data)->outputMode(o, flags, w, h); }
void onOutputDone(void *, wl_output *) {}
void onScale(void *, wl_output *, int32_t) {}
const wl_output_listener kOutput{onGeometry, onMode, onOutputDone, onScale, nullptr, nullptr};

void onBuffer(void *data, zwlr_screencopy_frame_v1 *, uint32_t format, uint32_t w, uint32_t h, uint32_t stride)
{
    static_cast<Screen *>(data)->frameBuffer(format, w, h, stride);
}
void onFlags(void *data, zwlr_screencopy_frame_v1 *, uint32_t flags) { static_cast<Screen *>(data)->frameFlags(flags); }
void onReady(void *data, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t) { static_cast<Screen *>(data)->frameReady(); }
void onFailed(void *data, zwlr_screencopy_frame_v1 *) { static_cast<Screen *>(data)->frameFailed(); }
void onDamage(void *data, zwlr_screencopy_frame_v1 *, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    static_cast<Screen *>(data)->frameDamage(x, y, w, h);
}
void onDmabuf(void *, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t) {}
void onBufferDone(void *data, zwlr_screencopy_frame_v1 *) { static_cast<Screen *>(data)->frameBufferDone(); }
const zwlr_screencopy_frame_v1_listener kFrame{onBuffer, onFlags, onReady, onFailed, onDamage, onDmabuf, onBufferDone};

uint32_t pixelsOf(uint32_t shm)
{
    switch (shm) {
    case WL_SHM_FORMAT_ARGB8888:
    case WL_SHM_FORMAT_XRGB8888: return kBGRX;   // B G R X in memory
    case WL_SHM_FORMAT_ABGR8888:
    case WL_SHM_FORMAT_XBGR8888: return kRGBX;
    default: return 0;
    }
}
}

Screen::Screen() = default;

Screen::~Screen()
{
    stopInput();
    if (m_frame) zwlr_screencopy_frame_v1_destroy(m_frame);
    for (Buffer &b : m_buffers) freeBuffer(b);
    if (m_display) {
        wl_display_flush(m_display);
        wl_display_disconnect(m_display);
    }
}

bool Screen::connect()
{
    m_display = wl_display_connect(nullptr);
    if (!m_display) return false;
    m_registry = wl_display_get_registry(m_display);
    wl_registry_add_listener(m_registry, &kRegistry, this);
    wl_display_roundtrip(m_display);   // the globals
    wl_display_roundtrip(m_display);   // the outputs' sizes
    if (wl_output *o = chosenOutput()) {
        for (const Output &out : m_outputs)
            if (out.output == o) {
                m_outputWidth = out.width;
                m_outputHeight = out.height;
            }
    }
    return m_shm && !m_outputs.empty() && m_outputWidth > 0;
}

int Screen::fd() const { return m_display ? wl_display_get_fd(m_display) : -1; }

void Screen::global(wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    const std::string i(interface);
    if (i == wl_shm_interface.name) {
        m_shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (i == wl_seat_interface.name && !m_seat) {
        m_seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
    } else if (i == wl_output_interface.name) {
        auto *o = static_cast<wl_output *>(wl_registry_bind(registry, name, &wl_output_interface, std::min(version, 2u)));
        wl_output_add_listener(o, &kOutput, this);
        m_outputs.push_back(Output{o});
    } else if (i == zwlr_screencopy_manager_v1_interface.name) {
        m_copierVersion = std::min(version, 3u);
        m_copier = static_cast<zwlr_screencopy_manager_v1 *>(wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, m_copierVersion));
    } else if (i == zwlr_virtual_pointer_manager_v1_interface.name) {
        m_pointerMakerVersion = std::min(version, 2u);
        m_pointerMaker = static_cast<zwlr_virtual_pointer_manager_v1 *>(
            wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, m_pointerMakerVersion));
    } else if (i == zwp_virtual_keyboard_manager_v1_interface.name) {
        m_keyboardMaker = static_cast<zwp_virtual_keyboard_manager_v1 *>(wl_registry_bind(registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1));
    }
}

void Screen::outputGeometry(wl_output *output, int x, int y)
{
    for (Output &o : m_outputs)
        if (o.output == output) {
            o.x = x;
            o.y = y;
        }
}

void Screen::outputMode(wl_output *output, uint32_t flags, int w, int h)
{
    if (!(flags & WL_OUTPUT_MODE_CURRENT)) return;
    for (Output &o : m_outputs)
        if (o.output == output) {
            o.width = w;
            o.height = h;
        }
}

// The screen at the top left of the desktop (the first one, if none is there)
wl_output *Screen::chosenOutput()
{
    for (const Output &o : m_outputs)
        if (o.x == 0 && o.y == 0) return o.output;
    return m_outputs.empty() ? nullptr : m_outputs.front().output;
}

uint32_t Screen::now() const
{
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint32_t(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void Screen::prepare()
{
    if (!m_display || m_reading) return;
    while (wl_display_prepare_read(m_display) != 0) wl_display_dispatch_pending(m_display);
    m_reading = true;
    wl_display_flush(m_display);
}

bool Screen::dispatch(bool readable)
{
    if (!m_display) return false;
    if (m_reading) {
        m_reading = false;
        if (readable) {
            if (wl_display_read_events(m_display) < 0) return false;
        } else {
            wl_display_cancel_read(m_display);
        }
    }
    if (wl_display_dispatch_pending(m_display) < 0) return false;
    wl_display_flush(m_display);
    return wl_display_get_error(m_display) == 0;
}

void Screen::flush()
{
    if (m_display) wl_display_flush(m_display);
}

// ---- pictures --------------------------------------------------------------------------------

bool Screen::makeBuffer(Buffer &b, uint32_t format, int width, int height, int stride)
{
    if (b.buffer && b.format == format && b.width == width && b.height == height && b.stride == stride) return true;
    freeBuffer(b);
    const size_t size = size_t(stride) * size_t(height);
    b.fd = memfd_create("zirah-remote-desktop", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (b.fd < 0) return false;
    if (ftruncate(b.fd, off_t(size)) != 0) {
        freeBuffer(b);
        return false;
    }
    void *m = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, b.fd, 0);
    if (m == MAP_FAILED) {
        freeBuffer(b);
        return false;
    }
    b.data = static_cast<uint8_t *>(m);
    b.size = size;
    wl_shm_pool *pool = wl_shm_create_pool(m_shm, b.fd, int32_t(size));
    b.buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_shm_pool_destroy(pool);
    b.width = width;
    b.height = height;
    b.stride = stride;
    b.format = format;
    return b.buffer != nullptr;
}

void Screen::freeBuffer(Buffer &b)
{
    if (b.buffer) wl_buffer_destroy(b.buffer);
    if (b.data) munmap(b.data, b.size);
    if (b.fd >= 0) close(b.fd);
    b = Buffer{};
}

void Screen::capture(FrameReady ready, std::function<void()> failed)
{
    if (!m_copier || m_frame) return;
    wl_output *output = chosenOutput();
    if (!output) {
        if (failed) failed();
        return;
    }
    m_ready = std::move(ready);
    m_failed = std::move(failed);
    m_damage.clear();
    m_bufferAsked = false;
    m_yInvert = false;
    m_frame = zwlr_screencopy_manager_v1_capture_output(m_copier, 1 /* the pointer drawn in */, output);
    zwlr_screencopy_frame_v1_add_listener(m_frame, &kFrame, this);
    wl_display_flush(m_display);
}

void Screen::frameBuffer(uint32_t format, uint32_t width, uint32_t height, uint32_t stride)
{
    if (!m_frame) return;
    if (!pixelsOf(format) || !makeBuffer(m_buffers[m_next], format, int(width), int(height), int(stride))) {
        frameFailed();
        return;
    }
    if (m_copierVersion < 3) frameBufferDone();   // no buffer_done before version 3
}

void Screen::frameBufferDone()
{
    if (!m_frame || m_bufferAsked || !m_buffers[m_next].buffer) return;
    m_bufferAsked = true;
    // Waits until something on the screen has changed: nothing is sent while it's still
    if (m_copierVersion >= 2) zwlr_screencopy_frame_v1_copy_with_damage(m_frame, m_buffers[m_next].buffer);
    else zwlr_screencopy_frame_v1_copy(m_frame, m_buffers[m_next].buffer);
    wl_display_flush(m_display);
}

void Screen::frameFlags(uint32_t flags) { m_yInvert = flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT; }

void Screen::frameDamage(uint32_t x, uint32_t y, uint32_t w, uint32_t h) { m_damage.push_back(Rect{int(x), int(y), int(w), int(h)}); }

void Screen::endFrame()
{
    if (m_frame) zwlr_screencopy_frame_v1_destroy(m_frame);
    m_frame = nullptr;
}

void Screen::frameReady()
{
    Buffer &b = m_buffers[m_next];
    endFrame();
    if (m_yInvert) {
        std::vector<uint8_t> row(size_t(b.stride));
        for (int y = 0; y < b.height / 2; ++y) {
            uint8_t *top = b.data + size_t(y) * size_t(b.stride), *bottom = b.data + size_t(b.height - 1 - y) * size_t(b.stride);
            memcpy(row.data(), top, row.size());
            memcpy(top, bottom, row.size());
            memcpy(bottom, row.data(), row.size());
        }
        for (Rect &r : m_damage) r.y = b.height - r.y - r.h;
    }
    m_latest.data = b.data;
    m_latest.width = b.width;
    m_latest.height = b.height;
    m_latest.stride = b.stride;
    m_latest.format = pixelsOf(b.format);
    m_latest.damage.clear();
    for (const Rect &r : m_damage)
        if (Rect c = r.clipped(b.width, b.height); !c.empty()) m_latest.damage.push_back(c);
    m_next ^= 1;   // the next picture into the other buffer: this one stays as it is
    // (the callback may ask for the next picture, which sets new ones)
    FrameReady ready = std::move(m_ready);
    m_ready = nullptr;
    m_failed = nullptr;
    if (ready) ready(m_latest);
}

void Screen::frameFailed()
{
    endFrame();
    std::function<void()> failed = std::move(m_failed);
    m_ready = nullptr;
    m_failed = nullptr;
    if (failed) failed();
}

// ---- keys and the pointer ------------------------------------------------------------------

namespace
{
// The keymap's text in sealed memory, for the compositor to read
int keymapFd(const std::string &keymap, size_t &size)
{
    const int fd = memfd_create("zirah-remote-desktop-keymap", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    size = keymap.size() + 1;
    if (write(fd, keymap.c_str(), size) != ssize_t(size)) {
        close(fd);
        return -1;
    }
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    return fd;
}
}

bool Screen::startInput(const std::string &keymap)
{
    if (m_keyboard || !canType() || !m_seat) return m_keyboard != nullptr;
    size_t size = 0;
    const int fd = keymapFd(keymap, size);
    if (fd < 0) return false;
    m_keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(m_keyboardMaker, m_seat);
    zwp_virtual_keyboard_v1_keymap(m_keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, uint32_t(size));
    close(fd);
    wl_output *output = chosenOutput();
    m_pointer = m_pointerMakerVersion >= 2 && output
                    ? zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(m_pointerMaker, m_seat, output)
                    : zwlr_virtual_pointer_manager_v1_create_virtual_pointer(m_pointerMaker, m_seat);
    wl_display_flush(m_display);
    return true;
}

void Screen::stopInput()
{
    if (m_keyboard) {
        for (uint32_t k : m_keysDown) zwp_virtual_keyboard_v1_key(m_keyboard, now(), k, WL_KEYBOARD_KEY_STATE_RELEASED);
        zwp_virtual_keyboard_v1_modifiers(m_keyboard, 0, 0, 0, 0);
        zwp_virtual_keyboard_v1_destroy(m_keyboard);
        m_keyboard = nullptr;
    }
    if (m_pointer) {
        for (uint32_t b : m_buttonsDown) zwlr_virtual_pointer_v1_button(m_pointer, now(), b, WL_POINTER_BUTTON_STATE_RELEASED);
        if (!m_buttonsDown.empty()) zwlr_virtual_pointer_v1_frame(m_pointer);
        zwlr_virtual_pointer_v1_destroy(m_pointer);
        m_pointer = nullptr;
    }
    m_keysDown.clear();
    m_buttonsDown.clear();
    if (m_display) wl_display_flush(m_display);
}

void Screen::releaseKeys()
{
    if (!m_keyboard) return;
    for (uint32_t k : m_keysDown) zwp_virtual_keyboard_v1_key(m_keyboard, now(), k, WL_KEYBOARD_KEY_STATE_RELEASED);
    m_keysDown.clear();
    zwp_virtual_keyboard_v1_modifiers(m_keyboard, 0, 0, 0, 0);
    if (m_display) wl_display_flush(m_display);
}

bool Screen::setKeymap(const std::string &keymap)
{
    if (!m_keyboard || keymap.empty()) return false;
    size_t size = 0;
    const int fd = keymapFd(keymap, size);
    if (fd < 0) return false;
    releaseKeys();
    // (the compositor gives its apps this keyboard's new keymap when it next types;
    // the computer's own keyboard keeps its own, so its layout comes back by itself)
    zwp_virtual_keyboard_v1_keymap(m_keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, uint32_t(size));
    close(fd);
    wl_display_flush(m_display);
    return true;
}

bool Screen::key(uint32_t evdev, bool down)
{
    if (!m_keyboard || evdev == 0) return false;
    // A key held down comes again and again from the other computer: once here,
    // where the apps repeat it themselves; and never let go of one it didn't press
    if (down && !m_keysDown.insert(evdev).second) return false;
    if (!down && !m_keysDown.erase(evdev)) return false;
    zwp_virtual_keyboard_v1_key(m_keyboard, now(), evdev, down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
    return true;
}

void Screen::modifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group)
{
    if (m_keyboard) zwp_virtual_keyboard_v1_modifiers(m_keyboard, depressed, latched, locked, group);
}

void Screen::move(int x, int y)
{
    if (!m_pointer || m_outputWidth <= 0) return;
    const int w = m_latest.width > 0 ? m_latest.width : m_outputWidth, h = m_latest.height > 0 ? m_latest.height : m_outputHeight;
    zwlr_virtual_pointer_v1_motion_absolute(m_pointer, now(), uint32_t(std::clamp(x, 0, w - 1)), uint32_t(std::clamp(y, 0, h - 1)), uint32_t(w), uint32_t(h));
    zwlr_virtual_pointer_v1_frame(m_pointer);
}

void Screen::button(uint32_t button, bool down)
{
    if (!m_pointer) return;
    // Each press once: Wayfire counts presses, and one too many keeps its grab (every
    // click here would then go to the window the other computer last pressed on)
    if (down) {
        if (!m_buttonsDown.insert(button).second) return;
    } else if (!m_buttonsDown.erase(button)) return;
    zwlr_virtual_pointer_v1_button(m_pointer, now(), button, down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(m_pointer);
}

void Screen::scroll(bool horizontal, double steps)
{
    if (!m_pointer || steps == 0) return;
    const uint32_t axis = horizontal ? WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;
    zwlr_virtual_pointer_v1_axis_source(m_pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
    const double whole = std::round(steps);
    if (whole != 0 && std::abs(steps - whole) < 1e-6) {
        // Whole notches: as a mouse wheel's, so apps scroll their own step
        zwlr_virtual_pointer_v1_axis_discrete(m_pointer, now(), axis, wl_fixed_from_double(whole * 15.0), int32_t(whole));
    } else {
        // Part of one (a touchpad's, a fine wheel's): smooth
        zwlr_virtual_pointer_v1_axis(m_pointer, now(), axis, wl_fixed_from_double(steps * 15.0));
    }
    zwlr_virtual_pointer_v1_frame(m_pointer);
}
}
