#include "screen.h"

#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"
#include "xdg-output-unstable-v1-client-protocol.h"
#include "zirah-pointer-v1-client-protocol.h"
#include "tilepng.h"

#include <linux/input-event-codes.h>
#include <wayland-client.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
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
void onGlobalRemove(void *data, wl_registry *, uint32_t name) { static_cast<Screen *>(data)->globalRemoved(name); }
const wl_registry_listener kRegistry{onGlobal, onGlobalRemove};

// (its position is always 0, 0 from wlroots: xdg-output says where it is)
void onGeometry(void *, wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *, const char *, int32_t) {}
void onMode(void *data, wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t) { static_cast<Screen *>(data)->outputMode(o, flags, w, h); }
void onOutputDone(void *, wl_output *) {}
void onScale(void *, wl_output *, int32_t) {}
void onName(void *data, wl_output *o, const char *name) { static_cast<Screen *>(data)->outputName(o, name); }
void onDescription(void *, wl_output *, const char *) {}
const wl_output_listener kOutput{onGeometry, onMode, onOutputDone, onScale, onName, onDescription};

void onPlace(void *data, zxdg_output_v1 *x, int32_t px, int32_t py) { static_cast<Screen *>(data)->outputPlace(x, px, py, false); }
void onPlaceSize(void *data, zxdg_output_v1 *x, int32_t w, int32_t h) { static_cast<Screen *>(data)->outputPlace(x, w, h, true); }
void onPlaceDone(void *, zxdg_output_v1 *) {}
void onPlaceName(void *, zxdg_output_v1 *, const char *) {}
void onPlaceDescription(void *, zxdg_output_v1 *, const char *) {}
const zxdg_output_v1_listener kPlace{onPlace, onPlaceSize, onPlaceDone, onPlaceName, onPlaceDescription};

Screen::Shot &shotOf(void *data) { return *static_cast<Screen::Shot *>(data); }
void onBuffer(void *data, zwlr_screencopy_frame_v1 *, uint32_t format, uint32_t w, uint32_t h, uint32_t stride)
{
    shotOf(data).screen->frameBuffer(shotOf(data), format, w, h, stride);
}
void onFlags(void *data, zwlr_screencopy_frame_v1 *, uint32_t flags) { shotOf(data).screen->frameFlags(shotOf(data), flags); }
void onReady(void *data, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t) { shotOf(data).screen->frameReady(shotOf(data)); }
void onFailed(void *data, zwlr_screencopy_frame_v1 *) { shotOf(data).screen->frameFailed(shotOf(data)); }
void onDamage(void *data, zwlr_screencopy_frame_v1 *, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    shotOf(data).screen->frameDamage(shotOf(data), x, y, w, h);
}
void onDmabuf(void *, zwlr_screencopy_frame_v1 *, uint32_t, uint32_t, uint32_t) {}
void onBufferDone(void *data, zwlr_screencopy_frame_v1 *) { shotOf(data).screen->frameBufferDone(shotOf(data)); }
const zwlr_screencopy_frame_v1_listener kFrame{onBuffer, onFlags, onReady, onFailed, onDamage, onDmabuf, onBufferDone};

void onPointerShape(void *data, zirah_pointer_v1 *p, int32_t fd, uint32_t w, uint32_t h, uint32_t sw, uint32_t sh, int32_t hx, int32_t hy, uint32_t scale)
{
    static_cast<Screen *>(data)->pointerShape(p, fd, w, h, sw, sh, hx, hy, scale);
}
void onPointerHidden(void *data, zirah_pointer_v1 *p) { static_cast<Screen *>(data)->pointerHidden(p); }
void onPointerDrawn(void *data, zirah_pointer_v1 *p, uint32_t in) { static_cast<Screen *>(data)->pointerDrawn(p, in != 0); }
void onPointerAt(void *data, zirah_pointer_v1 *p, int32_t x, int32_t y) { static_cast<Screen *>(data)->pointerAt(p, x, y); }
const zirah_pointer_v1_listener kPointerLook{onPointerShape, onPointerHidden, onPointerDrawn, onPointerAt};

// (the stream's clock: stream.cpp nowMs)
int64_t monotonicMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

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

// The compositor's own stand-ins (a twin of another connection's cover, the
// screen Wayfire keeps when every real one is off): never this computer's screens
bool standIn(const std::string &name) { return name.rfind("HEADLESS-", 0) == 0 || name.rfind("NOOP-", 0) == 0; }

const Frame kNoFrame;
}

Screen::Screen() = default;

Screen::~Screen()
{
    stopInput();
    watchPointer(false);
    if (m_pointerWatch) zirah_pointer_manager_v1_destroy(m_pointerWatch);
    for (std::unique_ptr<Shot> &s : m_shots) {
        if (!s) continue;
        endFrame(*s);
        for (Buffer &b : s->buffers) freeBuffer(b);
    }
    for (Output &o : m_outputs) {
        if (o.xdg) zxdg_output_v1_destroy(o.xdg);
        if (o.output) wl_output_destroy(o.output);
    }
    if (m_placer) zxdg_output_manager_v1_destroy(m_placer);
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
    wl_display_roundtrip(m_display);   // the outputs' sizes, names and places
    m_told = screens();
    return m_shm && !m_told.empty() && width() > 0;
}

int Screen::fd() const { return m_display ? wl_display_get_fd(m_display) : -1; }

int Screen::width() const
{
    const std::vector<ScreenInfo> s = screens();
    return s.empty() ? 0 : s.front().width;
}

int Screen::height() const
{
    const std::vector<ScreenInfo> s = screens();
    return s.empty() ? 0 : s.front().height;
}

void Screen::global(wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    const std::string i(interface);
    if (i == wl_shm_interface.name) {
        m_shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (i == wl_seat_interface.name && !m_seat) {
        m_seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
    } else if (i == wl_output_interface.name) {
        // (version 4: its name, as the shell names screens; the covered screen's twins by name)
        auto *o = static_cast<wl_output *>(wl_registry_bind(registry, name, &wl_output_interface, std::min(version, 4u)));
        wl_output_add_listener(o, &kOutput, this);
        Output out;
        out.output = o;
        out.global = name;
        m_outputs.push_back(out);
        place(m_outputs.back());
        if (m_watching) watch(m_outputs.back());
    } else if (i == zxdg_output_manager_v1_interface.name && !m_placer) {
        // (version 2 at most: its logical position and size come with each
        // change, and xdg_output.done after them; no more is needed here)
        m_placer = static_cast<zxdg_output_manager_v1 *>(wl_registry_bind(registry, name, &zxdg_output_manager_v1_interface, std::min(version, 2u)));
        for (Output &o : m_outputs) place(o);
    } else if (i == zwlr_screencopy_manager_v1_interface.name) {
        m_copierVersion = std::min(version, 3u);
        m_copier = static_cast<zwlr_screencopy_manager_v1 *>(wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, m_copierVersion));
    } else if (i == zwlr_virtual_pointer_manager_v1_interface.name) {
        m_pointerMakerVersion = std::min(version, 2u);
        m_pointerMaker = static_cast<zwlr_virtual_pointer_manager_v1 *>(
            wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, m_pointerMakerVersion));
    } else if (i == zirah_pointer_manager_v1_interface.name && !m_pointerWatch) {
        m_pointerWatch = static_cast<zirah_pointer_manager_v1 *>(wl_registry_bind(registry, name, &zirah_pointer_manager_v1_interface, 1));
    } else if (i == zwp_virtual_keyboard_manager_v1_interface.name) {
        m_keyboardMaker = static_cast<zwp_virtual_keyboard_manager_v1 *>(wl_registry_bind(registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1));
    }
}

// A screen went (unplugged, or a twin taken away): a picture asked for there
// fails by itself (the compositor says so)
void Screen::globalRemoved(uint32_t name)
{
    for (auto it = m_outputs.begin(); it != m_outputs.end(); ++it) {
        if (it->global != name) continue;
        if (it->pointer) zirah_pointer_v1_destroy(it->pointer);
        if (it->xdg) zxdg_output_v1_destroy(it->xdg);
        wl_output_destroy(it->output);
        m_outputs.erase(it);
        return;
    }
}

void Screen::place(Output &o)
{
    if (!m_placer || o.xdg || !o.output) return;
    o.xdg = zxdg_output_manager_v1_get_xdg_output(m_placer, o.output);
    zxdg_output_v1_add_listener(o.xdg, &kPlace, this);
}

void Screen::outputPlace(zxdg_output_v1 *xdg, int a, int b, bool size)
{
    for (Output &o : m_outputs) {
        if (o.xdg != xdg) continue;
        if (size) {
            o.place.w = a;
            o.place.h = b;
            o.sized = true;
        } else {
            o.place.x = a;
            o.place.y = b;
            o.placed = true;
        }
    }
}

// Where it is in the desktop; the only screen there: all of it, whatever its points
std::optional<Place> Screen::placeOf(const Output &o) const
{
    if (o.placed && o.sized && o.place.w > 0 && o.place.h > 0) return o.place;
    if (m_outputs.size() == 1 && o.width > 0 && o.height > 0) return Place{0, 0, o.width, o.height};
    return std::nullopt;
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

void Screen::outputName(wl_output *output, const char *name)
{
    for (Output &o : m_outputs)
        if (o.output == output) o.name = name ? name : "";
}

void Screen::want(const std::vector<std::string> &names) { m_wanted = names; }

// Covered: the twins the shell named, in its order (its real screens' left to
// right), never another screen instead. Not covered: this computer's own
// screens, left to right (then top to bottom), as the desktop has them
std::vector<ScreenInfo> Screen::screens() const
{
    std::vector<ScreenInfo> out;
    if (covered()) {
        for (const std::string &n : m_wanted)
            if (const Output *o = output(n); o && o->width > 0) out.push_back(ScreenInfo{o->name, o->width, o->height});
        return out;
    }
    std::vector<const Output *> own;
    for (const Output &o : m_outputs)
        if (!o.name.empty() && o.width > 0 && !standIn(o.name)) own.push_back(&o);
    // (without xdg-output, or before it said: as the compositor gave them)
    if (std::all_of(own.begin(), own.end(), [](const Output *o) { return o->placed; }))
        std::stable_sort(own.begin(), own.end(), [](const Output *a, const Output *b) { return leftOf(a->place, b->place); });
    for (const Output *o : own) out.push_back(ScreenInfo{o->name, o->width, o->height});
    return out;
}

bool Screen::changed()
{
    std::vector<ScreenInfo> now = screens();
    if (now == m_told) return false;
    m_told = std::move(now);
    return true;
}

bool Screen::has(const std::string &name) const
{
    for (const ScreenInfo &s : screens())
        if (s.name == name) return true;
    return false;
}

const Screen::Output *Screen::output(const std::string &name) const
{
    for (const Output &o : m_outputs)
        if (o.name == name) return &o;
    return nullptr;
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

Screen::Shot &Screen::shot(int feed)
{
    if (size_t(feed) >= m_shots.size()) m_shots.resize(size_t(feed) + 1);
    std::unique_ptr<Shot> &s = m_shots[size_t(feed)];
    if (!s) {
        s = std::make_unique<Shot>();
        s->screen = this;
    }
    return *s;
}

bool Screen::capturing(int feed) const
{
    return feed >= 0 && size_t(feed) < m_shots.size() && m_shots[size_t(feed)] && m_shots[size_t(feed)]->frame;
}

const Frame &Screen::latest(int feed) const
{
    if (feed < 0 || size_t(feed) >= m_shots.size() || !m_shots[size_t(feed)]) return kNoFrame;
    return m_shots[size_t(feed)]->latest;
}

void Screen::capture(int feed, const std::string &screen, FrameReady ready, std::function<void()> failed, bool whole)
{
    if (!m_copier || feed < 0 || capturing(feed)) return;
    const Output *o = has(screen) ? output(screen) : nullptr;
    if (!o) {
        if (failed) failed();
        return;
    }
    Shot &s = shot(feed);
    s.ready = std::move(ready);
    s.failed = std::move(failed);
    s.damage.clear();
    s.bufferAsked = false;
    s.yInvert = false;
    s.whole = whole;
    s.frame = zwlr_screencopy_manager_v1_capture_output(m_copier, m_pointerIn ? 1 : 0, o->output);
    zwlr_screencopy_frame_v1_add_listener(s.frame, &kFrame, &s);
    wl_display_flush(m_display);
}

void Screen::cancel(int feed)
{
    if (!capturing(feed)) return;
    Shot &s = *m_shots[size_t(feed)];
    endFrame(s);
    s.ready = nullptr;
    s.failed = nullptr;
}

void Screen::forget(int feed)
{
    if (feed < 0 || size_t(feed) >= m_shots.size() || !m_shots[size_t(feed)]) return;
    Shot &s = *m_shots[size_t(feed)];
    endFrame(s);
    for (Buffer &b : s.buffers) freeBuffer(b);
    m_shots[size_t(feed)].reset();
}

void Screen::frameBuffer(Shot &s, uint32_t format, uint32_t width, uint32_t height, uint32_t stride)
{
    if (!s.frame) return;
    if (!pixelsOf(format) || !makeBuffer(s.buffers[s.next], format, int(width), int(height), int(stride))) {
        frameFailed(s);
        return;
    }
    if (m_copierVersion < 3) frameBufferDone(s);   // no buffer_done before version 3
}

void Screen::frameBufferDone(Shot &s)
{
    if (!s.frame || s.bufferAsked || !s.buffers[s.next].buffer) return;
    s.bufferAsked = true;
    // Waits until something on the screen has changed: nothing is sent while it's
    // still (but a whole one at once: a screen another window had, or none had)
    if (m_copierVersion >= 2 && !s.whole) zwlr_screencopy_frame_v1_copy_with_damage(s.frame, s.buffers[s.next].buffer);
    else zwlr_screencopy_frame_v1_copy(s.frame, s.buffers[s.next].buffer);
    wl_display_flush(m_display);
}

void Screen::frameFlags(Shot &s, uint32_t flags) { s.yInvert = flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT; }

void Screen::frameDamage(Shot &s, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { s.damage.push_back(Rect{int(x), int(y), int(w), int(h)}); }

void Screen::endFrame(Shot &s)
{
    if (s.frame) zwlr_screencopy_frame_v1_destroy(s.frame);
    s.frame = nullptr;
}

void Screen::frameReady(Shot &s)
{
    Buffer &b = s.buffers[s.next];
    endFrame(s);
    if (s.yInvert) {
        std::vector<uint8_t> row(size_t(b.stride));
        for (int y = 0; y < b.height / 2; ++y) {
            uint8_t *top = b.data + size_t(y) * size_t(b.stride), *bottom = b.data + size_t(b.height - 1 - y) * size_t(b.stride);
            memcpy(row.data(), top, row.size());
            memcpy(top, bottom, row.size());
            memcpy(bottom, row.data(), row.size());
        }
        for (Rect &r : s.damage) r.y = b.height - r.y - r.h;
    }
    s.latest.data = b.data;
    s.latest.width = b.width;
    s.latest.height = b.height;
    s.latest.stride = b.stride;
    s.latest.format = pixelsOf(b.format);
    s.latest.damage.clear();
    for (const Rect &r : s.damage)
        if (Rect c = r.clipped(b.width, b.height); !c.empty()) s.latest.damage.push_back(c);
    s.next ^= 1;   // the next picture into the other buffer: this one stays as it is
    // (the callback may ask for the next picture, which sets new ones)
    FrameReady ready = std::move(s.ready);
    s.ready = nullptr;
    s.failed = nullptr;
    if (ready) ready(s.latest);
}

void Screen::frameFailed(Shot &s)
{
    endFrame(s);
    std::function<void()> failed = std::move(s.failed);
    s.ready = nullptr;
    s.failed = nullptr;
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
        // (its buttons let go first)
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

// One pointer for the whole desktop, made without a screen of its own (the
// compositor ignores one: place.h), moved to a spot inside the screen shown
bool Screen::move(const std::string &screen, int x, int y, int w, int h)
{
    const Output *o = has(screen) ? output(screen) : nullptr;
    if (!o || !m_keyboard || !m_pointerMaker) return false;
    if (w <= 0 || h <= 0) {
        w = o->width;
        h = o->height;
    }
    const std::optional<Place> in = placeOf(*o);
    if (!in) return false;
    // Every screen in the desktop (twins, this computer's own, another's cover):
    // the compositor counts the pointer's moves across all of them
    std::vector<Place> all;
    for (const Output &other : m_outputs) {
        const std::optional<Place> p = placeOf(other);
        if (!p) {
            if (other.width > 0) return false;   // one whose place isn't known yet: nowhere rather than wrong
            continue;
        }
        all.push_back(*p);
    }
    const std::optional<Spot> spot = spotOf(all, *in, x, y, w, h);
    if (!spot) return false;
    m_moved = Moved{screen, int(std::lround((std::clamp(x, 0, w - 1) + 0.5) * o->width / w - 0.5)), int(std::lround((std::clamp(y, 0, h - 1) + 0.5) * o->height / h - 0.5)),
                    monotonicMs()};
    if (!m_pointer) m_pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(m_pointerMaker, m_seat);
    zwlr_virtual_pointer_v1_motion_absolute(m_pointer, now(), spot->x, spot->y, spot->xExtent, spot->yExtent);
    zwlr_virtual_pointer_v1_frame(m_pointer);
    return true;
}

void Screen::button(uint32_t button, bool down)
{
    zwlr_virtual_pointer_v1 *p = m_pointer;
    if (!p) return;
    // Each press once: Wayfire counts presses, and one too many keeps its grab (every
    // click here would then go to the window the other computer last pressed on)
    if (down) {
        if (!m_buttonsDown.insert(button).second) return;
    } else if (!m_buttonsDown.erase(button)) return;
    zwlr_virtual_pointer_v1_button(p, now(), button, down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(p);
}

void Screen::scroll(bool horizontal, double steps)
{
    zwlr_virtual_pointer_v1 *p = m_pointer;
    if (!p || steps == 0) return;
    const uint32_t axis = horizontal ? WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;
    zwlr_virtual_pointer_v1_axis_source(p, WL_POINTER_AXIS_SOURCE_WHEEL);
    const double whole = std::round(steps);
    if (whole != 0 && std::abs(steps - whole) < 1e-6) {
        // Whole notches: as a mouse wheel's, so apps scroll their own step
        zwlr_virtual_pointer_v1_axis_discrete(p, now(), axis, wl_fixed_from_double(whole * 15.0), int32_t(whole));
    } else {
        // Part of one (a touchpad's, a fine wheel's): smooth
        zwlr_virtual_pointer_v1_axis(p, now(), axis, wl_fixed_from_double(steps * 15.0));
    }
    zwlr_virtual_pointer_v1_frame(p);
}

// ---- the pointer's picture -----------------------------------------------------------------

void Screen::watchPointer(bool on, bool leaveOut)
{
    if (!m_pointerWatch) return;
    m_watching = on;
    m_leaveOut = leaveOut;
    for (Output &o : m_outputs) {
        if (on) {
            watch(o);
        } else if (o.pointer) {
            zirah_pointer_v1_destroy(o.pointer);
            o.pointer = nullptr;
            o.look = PointerLook{};
        }
    }
    if (m_display) wl_display_flush(m_display);
}

void Screen::watch(Output &o)
{
    if (o.pointer || !o.output || !m_pointerWatch) return;
    // (2: kept in the pictures, and nothing told: a session whose app shows the
    // pictures' own pointer has no use for its shape, and the compositor reads none)
    o.pointer = zirah_pointer_manager_v1_get_pointer(m_pointerWatch, o.output, m_leaveOut ? 1 : 2);
    zirah_pointer_v1_add_listener(o.pointer, &kPointerLook, this);
}

Screen::Output *Screen::outputOf(zirah_pointer_v1 *p)
{
    for (Output &o : m_outputs)
        if (o.pointer == p) return &o;
    return nullptr;
}

const PointerLook *Screen::pointerLook(const std::string &screen) const
{
    const Output *o = output(screen);
    return o && o->pointer ? &o->look : nullptr;
}

// Its picture, premultiplied ARGB8888 (B G R A in memory), as PNG (RGBA). No
// picture (0 × 0, or one that can't be read here): its size and hot spot
// alone, and the app shows an arrow of its own, rather than the shape before
void Screen::pointerShape(zirah_pointer_v1 *p, int fd, uint32_t w, uint32_t h, uint32_t sw, uint32_t sh, int hx, int hy, uint32_t scale)
{
    Output *o = outputOf(p);
    if (!o || sw == 0 || sh == 0) {
        close(fd);
        return;
    }
    const size_t size = size_t(w) * size_t(h) * 4;
    struct stat st{};
    const bool fits = w > 0 && h > 0 && w <= 256 && h <= 256 && fstat(fd, &st) == 0 && st.st_size >= off_t(size);
    void *m = fits ? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    std::vector<uint8_t> out;
    if (m != MAP_FAILED) {
        std::vector<uint8_t> rgba(size);
        const uint8_t *s = static_cast<const uint8_t *>(m);
        for (size_t i = 0; i < size; i += 4) {
            const unsigned a = s[i + 3];
            // (back from premultiplied; a colour brighter than its alpha allows is as bright as it can be)
            auto un = [a](unsigned c) { return uint8_t(a ? std::min(255u, (c * 255 + a / 2) / a) : 0); };
            rgba[i] = un(s[i + 2]);
            rgba[i + 1] = un(s[i + 1]);
            rgba[i + 2] = un(s[i]);
            rgba[i + 3] = uint8_t(a);
        }
        munmap(m, size);
        if (!pngRgba(rgba.data(), int(w), int(h), out)) out.clear();
    }
    // (at most 512 of the screen's pixels: a bigger one shown that big, its hot spot where it falls)
    const int most = 512;
    const double shrink = std::min(1.0, double(most) / double(std::max(sw, sh)));
    PointerLook &l = o->look;
    l.shown = true;
    l.png = std::move(out);
    l.width = std::max(1, int(std::lround(sw * shrink)));
    l.height = std::max(1, int(std::lround(sh * shrink)));
    l.hotX = std::clamp(int(std::lround(hx * shrink)), 0, l.width - 1);
    l.hotY = std::clamp(int(std::lround(hy * shrink)), 0, l.height - 1);
    l.scale = int(std::clamp<uint32_t>(scale, 60, 960));
    ++l.number;
}

void Screen::pointerHidden(zirah_pointer_v1 *p)
{
    Output *o = outputOf(p);
    if (!o || (!o->look.shown && o->look.number)) return;
    o->look.shown = false;
    o->look.png.clear();
    o->look.x = o->look.y = -1;
    ++o->look.number;
}

void Screen::pointerDrawn(zirah_pointer_v1 *p, bool drawn)
{
    Output *o = outputOf(p);
    if (!o || o->look.drawn == drawn) return;
    o->look.drawn = drawn;
    ++o->look.number;
}

void Screen::pointerAt(zirah_pointer_v1 *p, int x, int y)
{
    if (Output *o = outputOf(p)) {
        o->look.x = x;
        o->look.y = y;
    }
}
}
