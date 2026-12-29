// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-wait-screen --stopped: the desktop keeps stopping and isn't started
// again any more (src/shell/keeper). A strip at the top of the screen says so
// and has the ways on. It covers as little as it can, and takes the keyboard
// only when it's clicked: the apps under it still work, and the work in them is
// what matters now. No Qt, as the wait screen: Qt, or what it needs of the
// graphics, may be the very thing that fails.
#include "waitwords.h"

#include <cairo.h>
#include <pango/pangocairo.h>
#include <wayland-client.h>

#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

#define QT_TRANSLATE_NOOP(context, text) text
static const char *const TITLE = QT_TRANSLATE_NOOP("zirah-wait-screen", "The desktop keeps stopping.");
static const char *const BODY = QT_TRANSLATE_NOOP("zirah-wait-screen", "Your open apps are still here. Save your work in them, then restart the computer.");
static const char *const AGAIN = QT_TRANSLATE_NOOP("zirah-wait-screen", "Try again");
static const char *const SIGN_OUT = QT_TRANSLATE_NOOP("zirah-wait-screen", "Log out");
static const char *const RESTART = QT_TRANSLATE_NOOP("zirah-wait-screen", "Restart");
static const char *const SURE_OUT = QT_TRANSLATE_NOOP("zirah-wait-screen", "Log out now?");
static const char *const SURE_RESTART = QT_TRANSLATE_NOOP("zirah-wait-screen", "Restart now?");
static const char *const LOST = QT_TRANSLATE_NOOP("zirah-wait-screen", "What you haven’t saved is lost.");
static const char *const NOT_YET = QT_TRANSLATE_NOOP("zirah-wait-screen", "Not yet");

namespace
{
constexpr int kAgain = 10, kSignOut = 11, kRestart = 12, kAskOut = 1, kAskRestart = 2, kBack = 3;
constexpr int WIDTH = 640, PAD = 20, SHADOW = 14, MARK = 44, BUTTON_H = 34, GAP = 10;

struct Button { std::string words; int does; bool main; double x = 0, y = 0, w = 0; };

struct Strip
{
    wl_display *display = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    zwlr_layer_shell_v1 *shell = nullptr;
    uint32_t shellVersion = 0;
    wl_output *output = nullptr;
    wl_seat *seat = nullptr;
    wl_pointer *pointer = nullptr;
    wl_keyboard *keyboard = nullptr;
    wl_surface *surface = nullptr;
    zwlr_layer_surface_v1 *layer = nullptr;
    cairo_surface_t *mark = nullptr;
    int outputWidth = 0, scale = 1;
    int width = 0, height = 0;             // the strip with its shadow, in surface units
    int page = 0;                          // 0, or the question: kAskOut, kAskRestart
    std::chrono::steady_clock::time_point since;   // when that page came
    int over = -1, down = -1, focus = -1;  // buttons
    double px = -1, py = -1;
    bool configured = false, dirty = false, closed = false;
    int result = 0;
    std::vector<Button> buttons;
};

struct Text
{
    PangoLayout *layout = nullptr;
    int w = 0, h = 0;
    Text(cairo_t *cr, const std::string &words, double size, bool bold, double room)
    {
        layout = pango_cairo_create_layout(cr);
        PangoFontDescription *f = pango_font_description_from_string("Sora, Noto Sans, sans-serif");
        pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
        pango_font_description_set_weight(f, bold ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_NORMAL);
        pango_layout_set_font_description(layout, f);
        pango_font_description_free(f);
        if (room > 0) {
            pango_layout_set_width(layout, int(room * PANGO_SCALE));
            pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        }
        pango_layout_set_text(layout, words.c_str(), -1);
        pango_layout_get_pixel_size(layout, &w, &h);
    }
    ~Text() { g_object_unref(layout); }
    Text(const Text &) = delete;
    void at(cairo_t *cr, double x, double y) const
    {
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, layout);
    }
};

void colour(cairo_t *cr, unsigned rgb, double a = 1) { cairo_set_source_rgba(cr, (rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0, a); }

void rounded(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

void choose(Strip &s, int page)
{
    s.page = page;
    s.since = std::chrono::steady_clock::now();
    s.over = s.down = -1;
    s.buttons.clear();
    if (page == 0) s.buttons = {{translated(AGAIN), kAgain, true}, {translated(SIGN_OUT), kAskOut, false}, {translated(RESTART), kAskRestart, false}};
    else s.buttons = {{translated(page == kAskOut ? SIGN_OUT : RESTART), page == kAskOut ? kSignOut : kRestart, true}, {translated(NOT_YET), kBack, false}};
    s.focus = s.focus >= 0 ? int(s.buttons.size()) - 1 : -1;
    s.dirty = true;
}

void press(Strip &s, int n)
{
    if (n < 0 || n >= int(s.buttons.size())) return;
    const int does = s.buttons[size_t(n)].does;
    if (does == kAskOut || does == kAskRestart) choose(s, does);
    else if (does == kBack) choose(s, 0);
    else s.result = does;
}

// Draws it, or only says how high it is (cr may be a picture of one point)
int paint(Strip &s, cairo_t *cr, bool draw)
{
    const std::string title = translated(s.page == kAskOut ? SURE_OUT : s.page == kAskRestart ? SURE_RESTART : TITLE);
    const std::string body = translated(s.page ? LOST : BODY);
    const double w = s.width - 2 * SHADOW, left = SHADOW, top = SHADOW, room = w - 2 * PAD - MARK - 16;
    const Text t(cr, title, 17, true, room), b(cr, body, 14, false, room);
    const bool rtl = pango_layout_get_direction(t.layout, 0) == PANGO_DIRECTION_RTL;

    // The buttons' places, from the far end; a second row when they don't fit (long words, a narrow screen)
    const double h1 = t.h + 4 + b.h;
    double y = top + PAD + std::max<double>(h1, MARK) + 16, x = left + w - PAD;
    for (size_t i = s.buttons.size(); i-- > 0;) {
        Button &n = s.buttons[i];
        const Text words(cr, n.words, 14, n.main, 0);
        n.w = std::max(84, words.w + 32);
        if (x - n.w < left + PAD && x < left + w - PAD) { x = left + w - PAD; y += BUTTON_H + GAP; }
        n.x = x - n.w;
        n.y = y;
        x = n.x - GAP;
    }
    const double h = y + BUTTON_H + PAD - top;
    if (rtl) for (Button &n : s.buttons) n.x = s.width - n.x - n.w;
    if (!draw) return int(std::ceil(h + 2 * SHADOW));

    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    for (int i = SHADOW; i > 0; i -= 2) {
        rounded(cr, left - i, top - i + 3, w + 2 * i, h + 2 * i - 3, 14 + i);
        colour(cr, 0x1B2B44, 0.028);
        cairo_fill(cr);
    }
    rounded(cr, left + 0.5, top + 0.5, w - 1, h - 1, 14);
    colour(cr, 0xFBFCFE);
    cairo_fill_preserve(cr);
    colour(cr, 0x9DB0C8);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    const double mx = rtl ? left + w - PAD - MARK : left + PAD, tx = rtl ? left + PAD : left + PAD + MARK + 16;
    if (s.mark) {
        const double size = std::max(cairo_image_surface_get_width(s.mark), cairo_image_surface_get_height(s.mark));
        cairo_save(cr);
        cairo_translate(cr, mx, top + PAD);
        cairo_scale(cr, MARK / size, MARK / size);
        cairo_set_source_surface(cr, s.mark, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    const double ty = top + PAD + std::max(0.0, (MARK - h1) / 2);
    colour(cr, 0x1F2A3A);
    t.at(cr, tx, ty);
    colour(cr, 0x4A586E);
    b.at(cr, tx, ty + t.h + 4);

    for (size_t i = 0; i < s.buttons.size(); ++i) {
        const Button &n = s.buttons[i];
        const bool over = s.over == int(i), down = over && s.down == int(i);
        if (s.focus == int(i)) {
            rounded(cr, n.x - 3, n.y - 3, n.w + 6, BUTTON_H + 6, 11);
            colour(cr, 0x2F6FB5, 0.45);
            cairo_fill(cr);
        }
        rounded(cr, n.x + 0.5, n.y + 0.5, n.w - 1, BUTTON_H - 1, 8);
        colour(cr, n.main ? (down ? 0x24527F : over ? 0x2C639B : 0x3D6FA8) : (down ? 0xDCE4EE : over ? 0xEBF0F6 : 0xFFFFFF));
        cairo_fill_preserve(cr);
        colour(cr, n.main ? 0x2C5685 : 0xB7C2D0);
        cairo_stroke(cr);
        const Text words(cr, n.words, 14, n.main, 0);
        colour(cr, n.main ? 0xFFFFFF : 0x1F2A3A);
        words.at(cr, std::floor(n.x + (n.w - words.w) / 2), std::floor(n.y + (BUTTON_H - words.h) / 2.0));
    }
    return int(std::ceil(h + 2 * SHADOW));
}

int measured(Strip &s)
{
    cairo_surface_t *one = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t *cr = cairo_create(one);
    const int h = paint(s, cr, false);
    cairo_destroy(cr);
    cairo_surface_destroy(one);
    return h;
}

void bufferDone(void *, wl_buffer *b) { wl_buffer_destroy(b); }
const wl_buffer_listener bufferListener = {bufferDone};

bool show(Strip &s)
{
    const int bw = s.width * s.scale, bh = s.height * s.scale, stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, bw);
    const size_t size = size_t(stride) * size_t(bh);
    const int fd = memfd_create("zirah-stopped", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, off_t(size)) < 0) { if (fd >= 0) close(fd); return false; }
    void *pixels = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) { close(fd); return false; }
    cairo_surface_t *target = cairo_image_surface_create_for_data(static_cast<unsigned char *>(pixels), CAIRO_FORMAT_ARGB32, bw, bh, stride);
    cairo_t *cr = cairo_create(target);
    cairo_scale(cr, s.scale, s.scale);
    paint(s, cr, true);
    cairo_destroy(cr);
    cairo_surface_flush(target);
    cairo_surface_destroy(target);
    munmap(pixels, size);
    // (a new picture each time: there are only a handful, and the compositor gives each back when it's done)
    wl_shm_pool *pool = wl_shm_create_pool(s.shm, fd, int32_t(size));
    wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, bw, bh, stride, WL_SHM_FORMAT_ARGB8888);
    wl_buffer_add_listener(buffer, &bufferListener, nullptr);
    wl_shm_pool_destroy(pool);
    close(fd);
    // Clicks beside the card are the app's below
    wl_region *card = wl_compositor_create_region(s.compositor);
    wl_region_add(card, SHADOW, SHADOW, s.width - 2 * SHADOW, s.height - 2 * SHADOW);
    wl_surface_set_input_region(s.surface, card);
    wl_region_destroy(card);
    wl_surface_set_buffer_scale(s.surface, s.scale);
    wl_surface_attach(s.surface, buffer, 0, 0);
    wl_surface_damage(s.surface, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(s.surface);
    s.dirty = false;
    return true;
}

int buttonAt(const Strip &s)
{
    for (size_t i = 0; i < s.buttons.size(); ++i)
        if (const Button &b = s.buttons[i]; s.px >= b.x && s.px < b.x + b.w && s.py >= b.y && s.py < b.y + BUTTON_H) return int(i);
    return -1;
}
void hover(Strip &s)
{
    const int at = buttonAt(s);
    if (at == s.over) return;
    s.over = at;
    s.dirty = true;
}

// The pointer
void pEnter(void *d, wl_pointer *, uint32_t, wl_surface *, wl_fixed_t x, wl_fixed_t y) { auto &s = *static_cast<Strip *>(d); s.px = wl_fixed_to_double(x); s.py = wl_fixed_to_double(y); hover(s); }
void pLeave(void *d, wl_pointer *, uint32_t, wl_surface *) { auto &s = *static_cast<Strip *>(d); s.px = s.py = -1; s.down = -1; hover(s); }
void pMotion(void *d, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y) { auto &s = *static_cast<Strip *>(d); s.px = wl_fixed_to_double(x); s.py = wl_fixed_to_double(y); hover(s); }
void pButton(void *d, wl_pointer *, uint32_t, uint32_t, uint32_t which, uint32_t state)
{
    auto &s = *static_cast<Strip *>(d);
    if (which != 0x110) return;      // BTN_LEFT
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        // The second half of a double click on "Log out" isn't the answer to "Log out now?",
        // whose button is at nearly the same place
        s.down = std::chrono::steady_clock::now() - s.since < std::chrono::milliseconds(600) ? -1 : s.over;
        s.focus = -1;
        s.dirty = true;
        return;
    }
    const int was = s.down;
    s.down = -1;
    s.dirty = true;
    if (was >= 0 && was == s.over) press(s, was);
}
void pAxis(void *, wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {}
const wl_pointer_listener pointerListener = {pEnter, pLeave, pMotion, pButton, pAxis};

// The keyboard: keys by their place (evdev), which Tab, Enter, Space, Escape and the arrows share everywhere
void kKeymap(void *, wl_keyboard *, uint32_t, int32_t fd, uint32_t) { close(fd); }
void kEnter(void *d, wl_keyboard *, uint32_t, wl_surface *, wl_array *) { auto &s = *static_cast<Strip *>(d); if (s.focus < 0) s.focus = 0; s.dirty = true; }
void kLeave(void *d, wl_keyboard *, uint32_t, wl_surface *) { auto &s = *static_cast<Strip *>(d); s.focus = -1; s.dirty = true; }
void kKey(void *d, wl_keyboard *, uint32_t, uint32_t, uint32_t key, uint32_t state)
{
    auto &s = *static_cast<Strip *>(d);
    if (state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    const int n = int(s.buttons.size());
    const int at = std::max(0, s.focus);
    if (key == 15 || key == 106 || key == 108) { s.focus = (at + 1) % n; s.dirty = true; }          // Tab, right, down
    else if (key == 105 || key == 103) { s.focus = (at + n - 1) % n; s.dirty = true; }              // left, up
    else if (key == 28 || key == 57 || key == 96) press(s, at);                                     // Enter, Space, the keypad's Enter
    else if (key == 1 && s.page) choose(s, 0);                                                      // Escape
}
void kMods(void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
const wl_keyboard_listener keyboardListener = {kKeymap, kEnter, kLeave, kKey, kMods, nullptr};

void seatCaps(void *d, wl_seat *seat, uint32_t caps)
{
    auto &s = *static_cast<Strip *>(d);
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !s.pointer) {
        s.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(s.pointer, &pointerListener, &s);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !s.keyboard) {
        s.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(s.keyboard, &keyboardListener, &s);
    }
}
void seatName(void *, wl_seat *, const char *) {}
const wl_seat_listener seatListener = {seatCaps, seatName};

void outGeometry(void *, wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t, const char *, const char *, int32_t) {}
void outMode(void *d, wl_output *, uint32_t flags, int32_t w, int32_t, int32_t) { if (flags & WL_OUTPUT_MODE_CURRENT) static_cast<Strip *>(d)->outputWidth = w; }
void outDone(void *, wl_output *) {}
void outScale(void *d, wl_output *, int32_t n) { static_cast<Strip *>(d)->scale = std::clamp(n, 1, 3); }
void outName(void *, wl_output *, const char *) {}
const wl_output_listener outputListener = {outGeometry, outMode, outDone, outScale, outName, outName};

void layerConfigure(void *d, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t, uint32_t)
{
    auto &s = *static_cast<Strip *>(d);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    s.configured = s.dirty = true;
}
void layerClosed(void *d, zwlr_layer_surface_v1 *) { static_cast<Strip *>(d)->closed = true; }
const zwlr_layer_surface_v1_listener layerListener = {layerConfigure, layerClosed};

void global(void *d, wl_registry *r, uint32_t name, const char *what, uint32_t version)
{
    auto &s = *static_cast<Strip *>(d);
    if (!strcmp(what, wl_compositor_interface.name)) s.compositor = static_cast<wl_compositor *>(wl_registry_bind(r, name, &wl_compositor_interface, std::min(version, 4u)));
    else if (!strcmp(what, wl_shm_interface.name)) s.shm = static_cast<wl_shm *>(wl_registry_bind(r, name, &wl_shm_interface, 1));
    else if (!strcmp(what, zwlr_layer_shell_v1_interface.name)) {
        s.shellVersion = std::min(version, 4u);
        s.shell = static_cast<zwlr_layer_shell_v1 *>(wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, s.shellVersion));
    } else if (!strcmp(what, wl_seat_interface.name) && !s.seat) {
        s.seat = static_cast<wl_seat *>(wl_registry_bind(r, name, &wl_seat_interface, std::min(version, 2u)));
        wl_seat_add_listener(s.seat, &seatListener, &s);
    } else if (!strcmp(what, wl_output_interface.name) && !s.output) {
        s.output = static_cast<wl_output *>(wl_registry_bind(r, name, &wl_output_interface, std::min(version, 4u)));
        wl_output_add_listener(s.output, &outputListener, &s);
    }
}
void globalGone(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registryListener = {global, globalGone};
}

int stoppedStrip()
{
    Strip s;
    // The crest alone: splash.png's name is white steel since Night steel (29
    // Dec 2026), made for the start-up screen's mid steel, not this white strip
    s.mark = cairo_image_surface_create_from_png("/usr/share/plymouth/themes/zirah/splash-door.png");
    if (cairo_surface_status(s.mark) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s.mark); s.mark = nullptr; }
    s.width = WIDTH + 2 * SHADOW;
    choose(s, 0);
    if (const char *picture = getenv("ZIRAH_STOPPED_PICTURE")) {
        // A picture of it, without a screen: ZIRAH_STOPPED_PAGE 1 or 2 is the question
        if (const char *page = getenv("ZIRAH_STOPPED_PAGE")) choose(s, atoi(page));
        s.height = measured(s);
        cairo_surface_t *target = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, s.width * 2, s.height * 2);
        cairo_t *cr = cairo_create(target);
        cairo_scale(cr, 2, 2);
        paint(s, cr, true);
        cairo_destroy(cr);
        const bool ok = cairo_surface_write_to_png(target, picture) == CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(target);
        return ok ? 0 : 1;
    }

    s.display = wl_display_connect(nullptr);
    if (!s.display) return 1;
    wl_registry_add_listener(wl_display_get_registry(s.display), &registryListener, &s);
    wl_display_roundtrip(s.display);
    wl_display_roundtrip(s.display);
    if (!s.compositor || !s.shm || !s.shell) return 1;
    if (s.outputWidth > 0) s.width = std::min(s.width, std::max(320, s.outputWidth / s.scale - 16));
    s.height = measured(s);

    s.surface = wl_compositor_create_surface(s.compositor);
    s.layer = zwlr_layer_shell_v1_get_layer_surface(s.shell, s.surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "zirah-stopped");
    zwlr_layer_surface_v1_set_anchor(s.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP);
    zwlr_layer_surface_v1_set_size(s.layer, uint32_t(s.width), uint32_t(s.height));
    if (s.shellVersion >= 4) zwlr_layer_surface_v1_set_keyboard_interactivity(s.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND);
    zwlr_layer_surface_v1_add_listener(s.layer, &layerListener, &s);
    wl_surface_commit(s.surface);

    while (!s.closed && !s.result) {
        if (s.configured && s.dirty) {
            const int h = measured(s);
            if (h != s.height) {
                // The question is shorter than what was there: a new size first, drawn when the compositor says so
                s.height = h;
                zwlr_layer_surface_v1_set_size(s.layer, uint32_t(s.width), uint32_t(h));
                s.configured = s.dirty = false;
                wl_surface_commit(s.surface);
            } else if (!show(s)) {
                break;
            }
        }
        wl_display_flush(s.display);
        pollfd p{wl_display_get_fd(s.display), POLLIN, 0};
        if (poll(&p, 1, -1) < 0 && errno != EINTR) break;
        if (p.revents & (POLLERR | POLLHUP)) break;
        if ((p.revents & POLLIN ? wl_display_dispatch(s.display) : wl_display_dispatch_pending(s.display)) < 0) break;
        hover(s);
    }
    const int result = s.result ? s.result : 1;
    zwlr_layer_surface_v1_destroy(s.layer);
    wl_surface_destroy(s.surface);
    wl_display_flush(s.display);
    wl_display_disconnect(s.display);
    return result;
}
