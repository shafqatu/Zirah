// zirah-wait-screen: the start-up screen's picture, with its blocks bar and a
// line saying what is happening, while the login screen or the desktop is
// still loading, so the screen is never black and empty (docs/design.md,
// "Start-up on slow disks"). Plain C++ with Cairo and Pango, no Qt: on a slow
// USB stick it must be on the screen long before a Qt program can be.
//
//   zirah-wait-screen --login -- PROGRAM [ARG...]
//       inside cage (zirah-greeter-session): shows "Opening the login
//       screen", then runs PROGRAM in its place; the picture goes as soon as
//       PROGRAM's own window is on the screen (cage gives that window the
//       focus, which this one loses).
//   zirah-wait-screen --welcome -- PROGRAM [ARG...]
//       the same for Welcome, the first start (zirah-welcome-session):
//       "Starting Zirah"
//   zirah-wait-screen --desktop
//       inside Wayfire, started first (wayfire.ini autostart): "Getting your
//       desktop ready" over everything, until the shell has drawn its windows
//       and says so with $XDG_RUNTIME_DIR/zirah-desktop-ready; at most a
//       minute, and a click takes it away (should the shell never say so).
//   zirah-wait-screen --stopped
//       a strip at the top of the desktop, not this picture: the desktop keeps
//       stopping and isn't started again by itself any more (stopped.cpp;
//       started by zirah-desktop-keeper, which reads what it ends with).
//   zirah-wait-screen --hand-over
//       as root, from the login service's account step after a good password
//       (/etc/pam.d/greetd, pam_exec): the desktop's first picture on the
//       kernel's own screen, and the text console off it, until the desktop's
//       compositor has the screen. The login screen's compositor takes its
//       pictures with it when it closes, and the kernel then shows its own
//       screen, where the text console drew a black screen with a cursor (and
//       on a development image the kernel's messages) for 0.4 s before
//       "Getting your desktop ready" (the combined check of 0.9.10 Beta).
//   zirah-wait-screen --leaving
//       as root, for the shell just before it ends the session (logging
//       out; zirah-leaving.socket, its connection): the same the other way
//       round, until the login screen's compositor has the screen. Black
//       there for 0.3 s otherwise, between "Logging out…" and the login
//       screen's wait (QEMU, 29 Dec 2026).
//   zirah-wait-screen --warm-up
//       during the start (zirah-gpu-warm-up.service), no window: loads the
//       graphics driver and draws one picture off the screen with it, as the
//       login screen's compositor will, so the parts of the driver it needs
//       are read from the disk while the start-up screen still moves. On a
//       slow USB stick cage took 7.5 s to load them, and the start-up screen
//       has to keep still meanwhile (it has let go of the screen).
//
// The bar continues the start-up screen's (Plymouth fills it to 80%, the
// login screen's wait the rest); how far it moves is guessed from how long
// the same wait took last time (~/.cache/zirah/wait-login, wait-desktop).
// The pictures are the start-up screen's own, from its theme folder.

#include "waitwords.h"

#include <cairo.h>
#include <cctype>
#include <dirent.h>
#include <dlfcn.h>
#include <pango/pangocairo.h>
#include <wayland-client.h>

// (the generated C names a parameter "namespace", a C++ keyword)
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "xdg-shell-client-protocol.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <linux/fb.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// The texts, marked for Zirah's translations (lupdate finds them here; the
// words are looked up in zirah_<language>.qm at run time, below)
#define QT_TRANSLATE_NOOP(context, text) text
static const char *const OPENING_LOGIN = QT_TRANSLATE_NOOP("zirah-wait-screen", "Opening the login screen…");
static const char *const DESKTOP_READY = QT_TRANSLATE_NOOP("zirah-wait-screen", "Getting your desktop ready…");
static const char *const STARTING = QT_TRANSLATE_NOOP("zirah-wait-screen", "Starting Zirah…");

static const char THEME[] = "/usr/share/plymouth/themes/zirah/";
static const char TRANSLATIONS[] = "/usr/share/zirah/translations";
static const char PROGRAM[] = "zirah-wait-screen";
static const char READY_FILE[] = "zirah-desktop-ready";
static const char UP_FILE[] = "zirah-wait-screen-up";
static const double LONGEST = 120;   // seconds: never stays longer than this
static const double LONGEST_DESKTOP = 60;   // over the desktop, which works under it

// ---------- the words in the person's language ----------------------------------
// zirah_<code>.qm as src/language/words.py writes it: sections (tag, length),
// 0x42 the hashes (ELF hash of the English text, offset), 0x69 the messages
// (3 translation in UTF-16BE, 8 comment, 6 English, 1 end).

static uint32_t elfHash(const std::string &s)
{
    uint32_t h = 0;
    for (unsigned char c : s) {
        h = (h << 4) + c;
        uint32_t g = h & 0xF0000000u;
        if (g) h ^= g >> 24;
        h &= ~g;
    }
    return h ? h : 1;
}

static uint32_t be32(const unsigned char *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

static std::string utf16beToUtf8(const unsigned char *p, size_t n)
{
    std::string out;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t c = uint32_t(p[i]) << 8 | p[i + 1];
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) {
            uint32_t d = uint32_t(p[i + 2]) << 8 | p[i + 3];
            if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
        }
        if (c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xC0 | c >> 6); out += char(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out += char(0xE0 | c >> 12); out += char(0x80 | (c >> 6 & 0x3F)); out += char(0x80 | (c & 0x3F)); }
        else { out += char(0xF0 | c >> 18); out += char(0x80 | (c >> 12 & 0x3F)); out += char(0x80 | (c >> 6 & 0x3F)); out += char(0x80 | (c & 0x3F)); }
    }
    return out;
}

static std::string readFile(const std::string &path, size_t limit = 64 << 20)
{
    std::string data;
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return data;
    char buf[65536];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0 && data.size() < limit) data.append(buf, size_t(n));
    close(fd);
    return data;
}

// The translation of english in the .qm file's words, or "" when it has none
static std::string lookUp(const std::string &qm, const std::string &english)
{
    const auto *d = reinterpret_cast<const unsigned char *>(qm.data());
    const size_t size = qm.size();
    if (size < 16) return {};
    const unsigned char *hashes = nullptr, *messages = nullptr;
    size_t hashesLen = 0, messagesLen = 0;
    for (size_t at = 16; at + 5 <= size;) {
        const unsigned tag = d[at];
        const size_t len = be32(d + at + 1);
        if (at + 5 + len > size) break;
        if (tag == 0x42) { hashes = d + at + 5; hashesLen = len; }
        if (tag == 0x69) { messages = d + at + 5; messagesLen = len; }
        at += 5 + len;
    }
    if (!hashes || !messages) return {};
    const uint32_t want = elfHash(english);
    for (size_t i = 0; i + 8 <= hashesLen; i += 8) {
        if (be32(hashes + i) != want) continue;
        size_t at = be32(hashes + i + 4);
        std::string translation, source;
        bool haveTranslation = false;
        while (at < messagesLen) {
            const unsigned tag = messages[at];
            if (tag == 1) break;
            if (at + 5 > messagesLen) break;
            const size_t len = be32(messages + at + 1);
            if (at + 5 + len > messagesLen) break;
            if (tag == 3 && !haveTranslation) { translation = utf16beToUtf8(messages + at + 5, len); haveTranslation = true; }
            if (tag == 6) source.assign(reinterpret_cast<const char *>(messages + at + 5), len);
            at += 5 + len;
        }
        if (source == english && haveTranslation) return translation;
    }
    return {};
}

// The languages this program speaks (programs.txt: "zirah-wait-screen ur ps …")
static bool speaks(const std::string &code)
{
    const std::string list = readFile(std::string(TRANSLATIONS) + "/programs.txt", 1 << 20);
    size_t at = 0;
    while (at < list.size()) {
        size_t end = list.find('\n', at);
        if (end == std::string::npos) end = list.size();
        const std::string line = list.substr(at, end - at);
        at = end + 1;
        if (line.compare(0, sizeof PROGRAM - 1, PROGRAM) != 0 || line.size() < sizeof PROGRAM || line[sizeof PROGRAM - 1] != ' ') continue;
        const std::string padded = line.substr(sizeof PROGRAM - 1) + " ";
        return padded.find(" " + code + " ") != std::string::npos;
    }
    return false;
}

// As Zirah's programs choose (src/language/language.cpp): LC_ALL or LANG,
// then LANGUAGE's list; "pt_BR" before "pt"; English when none is spoken
std::string translated(const char *english)
{
    static std::string qm;
    static bool looked = false;
    if (!looked) {
        looked = true;
        const char *all = getenv("LC_ALL");
        std::string wanted = all && *all ? all : (getenv("LANG") ? getenv("LANG") : "");
        if (wanted.empty() || wanted == "C" || wanted == "POSIX" || wanted.rfind("C.", 0) == 0) wanted.clear();
        else if (const char *list = getenv("LANGUAGE"); list && *list) wanted = list;
        size_t at = 0;
        while (at < wanted.size() && qm.empty()) {
            size_t end = wanted.find(':', at);
            if (end == std::string::npos) end = wanted.size();
            std::string name = wanted.substr(at, end - at);
            at = end + 1;
            name = name.substr(0, name.find_first_of(".@"));
            const std::string code = name.substr(0, name.find('_'));
            if (code.empty()) continue;
            if (code == "en") break;
            for (const std::string &c : {name, code}) {
                if (c.find('/') != std::string::npos || !speaks(c)) continue;
                qm = readFile(std::string(TRANSLATIONS) + "/zirah_" + c + ".qm");
                if (!qm.empty()) break;
            }
        }
    }
    if (qm.empty()) return english;
    std::string t = lookUp(qm, english);
    return t.empty() ? english : t;
}

// ---------- how long the wait took last time ------------------------------------

static std::string timeFile(const char *name)
{
    const char *cache = getenv("XDG_CACHE_HOME");
    std::string dir;
    if (cache && *cache == '/') dir = cache;
    else if (const char *home = getenv("HOME"); home && *home == '/') dir = std::string(home) + "/.cache";
    else return {};
    return dir + "/zirah/" + name;
}

static double lastTime(const char *name, double guess)
{
    const std::string f = timeFile(name);
    if (f.empty()) return guess;
    const double t = atof(readFile(f, 64).c_str());
    return t >= 1 && t <= LONGEST ? t : guess;
}

static void saveTime(const char *name, double seconds)
{
    const std::string f = timeFile(name);
    if (f.empty() || seconds < 0.5 || seconds > LONGEST) return;
    const std::string dir = f.substr(0, f.rfind('/'));
    mkdir(dir.substr(0, dir.rfind('/')).c_str(), 0700);
    mkdir(dir.c_str(), 0700);
    const std::string tmp = f + ".new";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return;
    char text[32];
    const int n = snprintf(text, sizeof text, "%.1f\n", seconds);
    const bool ok = write(fd, text, size_t(n)) == n;
    close(fd);
    if (ok) rename(tmp.c_str(), f.c_str());
    else unlink(tmp.c_str());
}

static double now()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return double(ts.tv_sec) + double(ts.tv_nsec) / 1e9;
}

// For the log: when this program was started and when its main() ran, in
// seconds since the computer started (as journalctl -o short-monotonic), so a
// slow start shows whether loading it or drawing took the time
static double execAt = 0, mainAt = 0;
static double processStart()
{
    char buf[1024];
    int fd = open("/proc/self/stat", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    const ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    const char *p = strrchr(buf, ')');
    // field 22 (starttime), counting from the state after ")"
    for (int field = 2; p && field < 22; ++field) p = strchr(p + 1, ' ');
    return p ? double(strtoull(p + 1, nullptr, 10)) / double(sysconf(_SC_CLK_TCK)) : 0;
}

// ---------- Wayland ----------------------------------------------------------------

enum class Mode { Login, Desktop };

struct Screen {
    Mode mode = Mode::Login;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    xdg_wm_base *wmBase = nullptr;
    zwlr_layer_shell_v1 *layerShell = nullptr;
    wl_output *output = nullptr;
    wl_seat *seat = nullptr;
    wl_pointer *pointer = nullptr;
    wl_surface *surface = nullptr;
    xdg_surface *xdgSurface = nullptr;
    xdg_toplevel *toplevel = nullptr;
    zwlr_layer_surface_v1 *layer = nullptr;
    int width = 0, height = 0;          // the surface's size, in its own units
    int bufferScale = 1;                // pixels per unit (Wayfire's integer scale)
    int outputWidth = 0, outputHeight = 0, outputMm[2] = {0, 0};
    bool configured = false, activated = false, deactivated = false, closed = false;
    bool busy = false;                  // the compositor still has our last picture
    wl_buffer *buffer = nullptr;
    void *pixels = nullptr;
    cairo_surface_t *band = nullptr;    // the picture under the bar, kept to redraw it
    size_t pixelsSize = 0;
    int bufferW = 0, bufferH = 0;
};

static void bufferRelease(void *data, wl_buffer *) { static_cast<Screen *>(data)->busy = false; }
static const wl_buffer_listener bufferListener = {bufferRelease};

static void wmPing(void *, xdg_wm_base *base, uint32_t serial) { xdg_wm_base_pong(base, serial); }
static const xdg_wm_base_listener wmBaseListener = {wmPing};

static void outputGeometry(void *data, wl_output *, int32_t, int32_t, int32_t w, int32_t h, int32_t, const char *, const char *, int32_t)
{
    auto *s = static_cast<Screen *>(data);
    s->outputMm[0] = w;
    s->outputMm[1] = h;
}
static void outputMode(void *data, wl_output *, uint32_t flags, int32_t w, int32_t h, int32_t)
{
    if (!(flags & WL_OUTPUT_MODE_CURRENT)) return;
    static_cast<Screen *>(data)->outputWidth = w;
    static_cast<Screen *>(data)->outputHeight = h;
}
static void outputDone(void *, wl_output *) {}
static void outputScale(void *data, wl_output *, int32_t factor)
{
    auto *s = static_cast<Screen *>(data);
    if (s->mode == Mode::Desktop && factor >= 1) s->bufferScale = factor > 2 ? 2 : factor;
}
static void outputName(void *, wl_output *, const char *) {}
static void outputDescription(void *, wl_output *, const char *) {}
static const wl_output_listener outputListener = {outputGeometry, outputMode, outputDone, outputScale, outputName, outputDescription};

// Over the desktop a click takes the picture away (should the shell never say
// it's drawn); a button let go, so the click isn't half given to what's below
static void pointerEnter(void *, wl_pointer *, uint32_t, wl_surface *, wl_fixed_t, wl_fixed_t) {}
static void pointerLeave(void *, wl_pointer *, uint32_t, wl_surface *) {}
static void pointerMotion(void *, wl_pointer *, uint32_t, wl_fixed_t, wl_fixed_t) {}
static void pointerButton(void *data, wl_pointer *, uint32_t, uint32_t, uint32_t, uint32_t state)
{
    if (state == WL_POINTER_BUTTON_STATE_RELEASED) static_cast<Screen *>(data)->closed = true;
}
static void pointerAxis(void *, wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {}
static const wl_pointer_listener pointerListener = {pointerEnter, pointerLeave, pointerMotion, pointerButton, pointerAxis};

static void seatCapabilities(void *data, wl_seat *seat, uint32_t caps)
{
    auto *s = static_cast<Screen *>(data);
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !s->pointer) {
        s->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(s->pointer, &pointerListener, s);
    }
}
static void seatName(void *, wl_seat *, const char *) {}
static const wl_seat_listener seatListener = {seatCapabilities, seatName};

static void registryGlobal(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    auto *s = static_cast<Screen *>(data);
    if (!strcmp(interface, wl_compositor_interface.name))
        s->compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, version < 4 ? version : 4));
    else if (!strcmp(interface, wl_shm_interface.name))
        s->shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
    else if (!strcmp(interface, xdg_wm_base_interface.name)) {
        s->wmBase = static_cast<xdg_wm_base *>(wl_registry_bind(registry, name, &xdg_wm_base_interface, 1));
        xdg_wm_base_add_listener(s->wmBase, &wmBaseListener, s);
    } else if (!strcmp(interface, zwlr_layer_shell_v1_interface.name))
        s->layerShell = static_cast<zwlr_layer_shell_v1 *>(wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1));
    else if (!strcmp(interface, wl_seat_interface.name) && !s->seat && s->mode == Mode::Desktop) {
        s->seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, version < 2 ? version : 2));
        wl_seat_add_listener(s->seat, &seatListener, s);
    } else if (!strcmp(interface, wl_output_interface.name) && !s->output) {
        s->output = static_cast<wl_output *>(wl_registry_bind(registry, name, &wl_output_interface, version < 4 ? version : 4));
        wl_output_add_listener(s->output, &outputListener, s);
    }
}
static void registryRemove(void *, wl_registry *, uint32_t) {}
static const wl_registry_listener registryListener = {registryGlobal, registryRemove};

static void xdgSurfaceConfigure(void *data, xdg_surface *surface, uint32_t serial)
{
    xdg_surface_ack_configure(surface, serial);
    static_cast<Screen *>(data)->configured = true;
}
static const xdg_surface_listener xdgSurfaceListener = {xdgSurfaceConfigure};

static void toplevelConfigure(void *data, xdg_toplevel *, int32_t w, int32_t h, wl_array *states)
{
    auto *s = static_cast<Screen *>(data);
    if (w > 0 && h > 0) { s->width = w; s->height = h; }
    bool active = false;
    for (auto *st = static_cast<uint32_t *>(states->data);
         reinterpret_cast<char *>(st) < static_cast<char *>(states->data) + states->size; ++st)
        if (*st == XDG_TOPLEVEL_STATE_ACTIVATED) active = true;
    // The login screen's window took the focus: it is on the screen now
    if (s->activated && !active) s->deactivated = true;
    if (active) s->activated = true;
}
static void toplevelClose(void *data, xdg_toplevel *) { static_cast<Screen *>(data)->closed = true; }
static void toplevelBounds(void *, xdg_toplevel *, int32_t, int32_t) {}
static void toplevelCapabilities(void *, xdg_toplevel *, wl_array *) {}
static const xdg_toplevel_listener toplevelListener = {toplevelConfigure, toplevelClose, toplevelBounds, toplevelCapabilities};

static void layerConfigure(void *data, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t w, uint32_t h)
{
    auto *s = static_cast<Screen *>(data);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    if (w > 0 && h > 0) { s->width = int(w); s->height = int(h); }
    s->configured = true;
}
static void layerClosed(void *data, zwlr_layer_surface_v1 *) { static_cast<Screen *>(data)->closed = true; }
static const zwlr_layer_surface_v1_listener layerListener = {layerConfigure, layerClosed};

// ---------- the picture --------------------------------------------------------------

struct Pictures {
    cairo_surface_t *background = nullptr, *mark = nullptr, *trough = nullptr, *block = nullptr, *shade = nullptr;
};

static cairo_surface_t *picture(const char *name)
{
    cairo_surface_t *p = cairo_image_surface_create_from_png((std::string(THEME) + name).c_str());
    if (cairo_surface_status(p) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(p); return nullptr; }
    return p;
}

static int pw(cairo_surface_t *p) { return p ? cairo_image_surface_get_width(p) : 0; }
static int ph(cairo_surface_t *p) { return p ? cairo_image_surface_get_height(p) : 0; }

// The bar's measures, as in the start-up screen (zirah.script, branding/
// bar-trough.svg and bar-block.svg): a 340 x 14 trough, 24 blocks of 12 x 8,
// 2 apart and 3 in; the percentage 10 to its right, the two centred together
static const int BLOCKS = 24, TROUGH_W = 340, TROUGH_H = 14, BLOCK_W = 12, BLOCK_H = 8, BLOCK_GAP = 2, BLOCK_INSET = 3;
static const int PCT_GAP = 10, PCT_ROOM = 34;
// The status line's band, from the bar's top: the line's picture is 22 high
// at 26 below the bar's top (baseline 16 into it); 8 more for descenders
static const int BAND_ABOVE = 6, BAND_BELOW = 26 + 22 + 8;

struct Layout {
    double scale = 1;       // pixels per start-up-screen pixel
    double cx = 0, barX = 0, barY = 0;
};

static Layout layoutFor(const Pictures &pics, double w, double h, double scale)
{
    Layout l;
    l.scale = scale;
    const double lw = w / scale, lh = h / scale;
    const double markH = pics.mark ? ph(pics.mark) : 200;
    const double top = std::floor(lh / 2 - (markH + 40 + 120) / 2);
    l.cx = std::floor(lw / 2);
    l.barX = std::floor(l.cx - (TROUGH_W + PCT_GAP + PCT_ROOM) / 2.0);
    l.barY = top + markH + 40;
    return l;
}

// Everything but the bar: the start-up screen's colours (Night steel since 29
// Dec 2026: background.png's own #7E8691 to #636A74), its background, the
// crest's shadow and the mark
static void paintBase(cairo_t *cr, const Pictures &pics, double w, double h, const Layout &l)
{
    cairo_pattern_t *sky = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(sky, 0, 0x7E / 255.0, 0x86 / 255.0, 0x91 / 255.0);
    cairo_pattern_add_color_stop_rgb(sky, 1, 0x63 / 255.0, 0x6A / 255.0, 0x74 / 255.0);
    cairo_set_source(cr, sky);
    cairo_paint(cr);
    cairo_pattern_destroy(sky);
    if (pics.background) {
        cairo_save(cr);
        cairo_scale(cr, w / pw(pics.background), h / ph(pics.background));
        cairo_set_source_surface(cr, pics.background, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    if (pics.mark) {
        cairo_save(cr);
        cairo_scale(cr, l.scale, l.scale);
        const double markH = ph(pics.mark);
        // the crest's shadow, as zirah.script places it: its middle 6 below the
        // crest's (splash.png's 150, 128)
        if (pics.shade) {
            cairo_set_source_surface(cr, pics.shade, std::floor(l.cx - pw(pics.shade) / 2.0),
                                     l.barY - 40 - markH + 128 + 6 - ph(pics.shade) / 2.0);
            cairo_paint(cr);
        }
        cairo_set_source_surface(cr, pics.mark, std::floor(l.cx - pw(pics.mark) / 2.0), l.barY - 40 - markH);
        cairo_paint(cr);
        cairo_restore(cr);
    }
}

// Pango text at the start-up screen's small style (Sora 14 px, #F3F5F8 since
// Night steel, #5A6880 until then), its baseline at y, over a faint shadow
// one pixel down (branding/startup-text.py's: the words are light on mid steel)
static void showText(cairo_t *cr, PangoLayout *layout, const std::string &text, double x, double baseline, bool centred)
{
    pango_layout_set_text(layout, text.c_str(), -1);
    int tw, th;
    pango_layout_get_pixel_size(layout, &tw, &th);
    const double b = pango_layout_get_baseline(layout) / double(PANGO_SCALE);
    const double tx = centred ? std::floor(x - tw / 2.0) : x, ty = std::round(baseline - b);
    cairo_save(cr);
    cairo_set_source_rgba(cr, 0x0B / 255.0, 0x0F / 255.0, 0x16 / 255.0, 0.35);
    cairo_move_to(cr, tx, ty + 1);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
    cairo_move_to(cr, tx, ty);
    pango_cairo_show_layout(cr, layout);
}

// The bar, its percentage and the status line (over the band the base was
// put back on)
static void paintBar(cairo_t *cr, const Pictures &pics, const Layout &l, int percent, const std::string &text)
{
    cairo_save(cr);
    cairo_scale(cr, l.scale, l.scale);
    if (pics.trough) {
        cairo_set_source_surface(cr, pics.trough, l.barX, l.barY);
        cairo_paint(cr);
    } else {
        cairo_rectangle(cr, l.barX + 0.5, l.barY + 0.5, TROUGH_W - 1, TROUGH_H - 1);
        cairo_set_source_rgb(cr, 0x3F / 255.0, 0x45 / 255.0, 0x4D / 255.0);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0x98 / 255.0, 0xA1 / 255.0, 0xAC / 255.0);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    const int filled = std::min(BLOCKS, percent * BLOCKS / 100);
    for (int i = 0; i < filled; i++) {
        const double x = l.barX + BLOCK_INSET + i * (BLOCK_W + BLOCK_GAP), y = l.barY + BLOCK_INSET;
        if (pics.block) {
            cairo_set_source_surface(cr, pics.block, x, y);
            cairo_paint(cr);
        } else {
            cairo_set_source_rgb(cr, 0x9C / 255.0, 0xC0 / 255.0, 0xEC / 255.0);
            cairo_rectangle(cr, x, y, BLOCK_W, BLOCK_H);
            cairo_fill(cr);
        }
    }
    // The words: not in the very first picture, as Pango's first look at the
    // fonts can take a while on a slow disk and the bar should be up first
    if (!text.empty()) {
        PangoLayout *layout = pango_cairo_create_layout(cr);
        PangoFontDescription *font = pango_font_description_from_string("Sora");
        pango_font_description_set_absolute_size(font, 14 * PANGO_SCALE);
        pango_layout_set_font_description(layout, font);
        cairo_set_source_rgb(cr, 0xF3 / 255.0, 0xF5 / 255.0, 0xF8 / 255.0);
        char pct[16];
        snprintf(pct, sizeof pct, "%d%%", percent);
        // (the start-up screen's digits: 22 high, centred on the bar, baseline 16 in)
        showText(cr, layout, pct, l.barX + TROUGH_W + PCT_GAP, l.barY + TROUGH_H / 2.0 - 11 + 16, false);
        showText(cr, layout, text, l.cx, l.barY + 26 + 16, true);
        pango_font_description_free(font);
        g_object_unref(layout);
    }
    cairo_restore(cr);
}

static bool draw(Screen &s, const Pictures &pics, int percent, const std::string &text)
{
    // A first configure without a size (the compositor leaves it to us): the
    // whole screen, as cage makes every window
    if (s.configured && (s.width <= 0 || s.height <= 0) && s.outputWidth > 0 && s.outputHeight > 0) {
        s.width = s.outputWidth / s.bufferScale;
        s.height = s.outputHeight / s.bufferScale;
    }
    if (!s.configured || s.busy || s.width <= 0 || s.height <= 0) return false;
    const int bw = s.width * s.bufferScale, bh = s.height * s.bufferScale;
    const int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, bw);
    const size_t size = size_t(stride) * size_t(bh);
    bool whole = false;
    if (!s.buffer || bw != s.bufferW || bh != s.bufferH) {
        if (s.buffer) { wl_buffer_destroy(s.buffer); s.buffer = nullptr; }
        if (s.pixels) { munmap(s.pixels, s.pixelsSize); s.pixels = nullptr; }
        if (s.band) { cairo_surface_destroy(s.band); s.band = nullptr; }
        int fd = memfd_create("zirah-wait-screen", MFD_CLOEXEC);
        if (fd < 0 || ftruncate(fd, off_t(size)) < 0) { if (fd >= 0) close(fd); return false; }
        s.pixels = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (s.pixels == MAP_FAILED) { s.pixels = nullptr; close(fd); return false; }
        wl_shm_pool *pool = wl_shm_create_pool(s.shm, fd, int32_t(size));
        s.buffer = wl_shm_pool_create_buffer(pool, 0, bw, bh, stride, WL_SHM_FORMAT_XRGB8888);
        wl_buffer_add_listener(s.buffer, &bufferListener, &s);
        wl_shm_pool_destroy(pool);
        close(fd);
        s.pixelsSize = size;
        s.bufferW = bw;
        s.bufferH = bh;
        whole = true;
    }
    // The start-up screen's own size on this screen: Plymouth doubles it on
    // dense screens (at least 1200 pixels high and over 192 dots an inch);
    // under Wayfire, the screen's scale
    double scale = s.bufferScale;
    if (s.mode == Mode::Login && s.outputHeight >= 1200 && s.outputMm[1] > 0 && s.outputHeight / (s.outputMm[1] / 25.4) > 192) scale = 2;
    const Layout l = layoutFor(pics, bw, bh, scale);
    const int bandY = std::max(0, int(std::floor((l.barY - BAND_ABOVE) * scale)));
    const int bandH = std::min(bh - bandY, int(std::ceil((BAND_ABOVE + BAND_BELOW) * scale)));
    cairo_surface_t *target = cairo_image_surface_create_for_data(static_cast<unsigned char *>(s.pixels), CAIRO_FORMAT_RGB24, bw, bh, stride);
    cairo_t *cr = cairo_create(target);
    if (whole) {
        // The whole picture once; the bar's band of it is kept, to put back
        // under each new bar (the compositor has given the buffer back by now,
        // with the last picture still in it)
        paintBase(cr, pics, bw, bh, l);
        cairo_surface_flush(target);
        s.band = cairo_image_surface_create(CAIRO_FORMAT_RGB24, bw, std::max(1, bandH));
        cairo_t *c = cairo_create(s.band);
        cairo_set_source_surface(c, target, 0, -bandY);
        cairo_set_operator(c, CAIRO_OPERATOR_SOURCE);
        cairo_paint(c);
        cairo_destroy(c);
    } else if (s.band) {
        cairo_set_source_surface(cr, s.band, 0, bandY);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_rectangle(cr, 0, bandY, bw, bandH);
        cairo_fill(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    }
    paintBar(cr, pics, l, percent, text);
    cairo_destroy(cr);
    cairo_surface_flush(target);
    cairo_surface_destroy(target);
    if (s.bufferScale > 1) wl_surface_set_buffer_scale(s.surface, s.bufferScale);
    wl_surface_attach(s.surface, s.buffer, 0, 0);
    if (whole || wl_surface_get_version(s.surface) < WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION)
        wl_surface_damage(s.surface, 0, 0, INT32_MAX, INT32_MAX);
    else
        wl_surface_damage_buffer(s.surface, 0, bandY, bw, bandH);
    wl_surface_commit(s.surface);
    s.busy = true;
    return true;
}

// How far the bar is after t of an expected e seconds, from start to just short
// of the end: quick at first, slower as it nears the end, never done by itself
static int progress(double start, double span, double t, double e)
{
    const double f = t / e;
    double share = f <= 1 ? 0.9 * (1 - std::exp(-2 * f)) / (1 - std::exp(-2.0)) : 0.9 + 0.08 * (1 - std::exp(-(f - 1)));
    return int(start + span * share);
}

static std::string runtimeFile(const char *name = READY_FILE)
{
    const char *dir = getenv("XDG_RUNTIME_DIR");
    if (!dir || *dir != '/') return {};
    return std::string(dir) + "/" + name;
}

// The start-up screen (Plymouth) keeps its picture up until this one's is on
// the screen: zirah-plymouth-done (root) ends it when this file appears. Also
// when this gives up, so it never waits for nothing.
static void tellStartupScreen()
{
    const std::string f = runtimeFile(UP_FILE);
    if (f.empty()) return;
    int fd = open(f.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (fd >= 0) close(fd);
}

// Shows the picture until the wait is over. shown: a pipe told once the
// picture is on the screen (the login screen starts then).
static int run(Mode mode, int shown, const char *english, const char *key)
{
    const double started = now();
    Screen s;
    s.mode = mode;
    int watch = -1;
    std::string ready;
    if (mode == Mode::Desktop) {
        ready = runtimeFile();
        if (ready.empty()) return 1;
        watch = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
        const std::string dir = ready.substr(0, ready.rfind('/'));
        if (watch < 0 || inotify_add_watch(watch, dir.c_str(), IN_CREATE | IN_MOVED_TO | IN_CLOSE_WRITE) < 0) return 1;
        // The desktop drew itself already (a fast computer): nothing to cover
        if (access(ready.c_str(), F_OK) == 0) return 0;
    }
    s.display = wl_display_connect(nullptr);
    if (!s.display) return 1;
    s.registry = wl_display_get_registry(s.display);
    wl_registry_add_listener(s.registry, &registryListener, &s);
    wl_display_roundtrip(s.display);
    wl_display_roundtrip(s.display);
    if (!s.compositor || !s.shm) return 1;
    s.surface = wl_compositor_create_surface(s.compositor);
    if (mode == Mode::Desktop) {
        if (!s.layerShell) return 1;
        s.layer = zwlr_layer_shell_v1_get_layer_surface(s.layerShell, s.surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "zirah-wait-screen");
        zwlr_layer_surface_v1_set_anchor(s.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM
                                                      | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_exclusive_zone(s.layer, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(s.layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
        zwlr_layer_surface_v1_add_listener(s.layer, &layerListener, &s);
    } else {
        if (!s.wmBase) return 1;
        s.xdgSurface = xdg_wm_base_get_xdg_surface(s.wmBase, s.surface);
        xdg_surface_add_listener(s.xdgSurface, &xdgSurfaceListener, &s);
        s.toplevel = xdg_surface_get_toplevel(s.xdgSurface);
        xdg_toplevel_add_listener(s.toplevel, &toplevelListener, &s);
        xdg_toplevel_set_app_id(s.toplevel, "zirah-wait-screen");
        xdg_toplevel_set_fullscreen(s.toplevel, nullptr);
    }
    wl_surface_commit(s.surface);

    Pictures pics{picture("background.png"), picture("splash.png"), picture("bar-trough.png"), picture("bar-block.png"), picture("crest-shadow.png")};
    const double expected = lastTime(key, mode == Mode::Login ? 15 : 12);
    const double longest = mode == Mode::Login ? LONGEST : LONGEST_DESKTOP;
    const std::string text = translated(english);
    const double start = mode == Mode::Login ? 80 : 0, span = mode == Mode::Login ? 20 : 100;

    int lastPercent = -1;
    bool up = false, worded = false, done = false;
    double finishAt = 0;
    while (!s.closed) {
        const double t = now() - started;
        const char *why = nullptr;
        if (t > longest) why = "waited too long";
        else if (mode == Mode::Login && s.deactivated) { saveTime(key, t); why = "the next window is on the screen"; }
        else if (finishAt && now() >= finishAt) why = "the desktop is drawn";
        // Not up within 2.5 s (the login screen starts after 3 s anyway): stay
        // away, or this picture would come up over the login screen
        else if (mode == Mode::Login && !up && t > 2.5) why = "not up in time";
        if (why) {
            fprintf(stderr, "zirah-wait-screen: gone after %.2f s, %s\n", t, why);
            break;
        }
        const int percent = done ? 100 : progress(start, span, t, expected);
        if ((percent != lastPercent || (up && !worded)) && draw(s, pics, percent, up ? text : std::string())) {
            lastPercent = percent;
            worded = up;
            if (!up) {
                up = true;
                fprintf(stderr, "zirah-wait-screen: up after %.2f s (%dx%d); started at %.2f s, main() at %.2f s, up at %.2f s since the computer started\n",
                        now() - started, s.width, s.height, execAt, mainAt, now());
                if (mode == Mode::Login) tellStartupScreen();
                if (shown >= 0) {
                    // On the screen: the login screen may start now
                    wl_display_flush(s.display);
                    (void)!write(shown, "1", 1);
                    close(shown);
                    shown = -1;
                }
            }
        }
        wl_display_flush(s.display);
        pollfd fds[2] = {{wl_display_get_fd(s.display), POLLIN, 0}, {watch, POLLIN, 0}};
        if (poll(fds, watch >= 0 ? 2 : 1, 100) < 0 && errno != EINTR) break;
        if (fds[0].revents & (POLLERR | POLLHUP)) break;
        if (fds[0].revents & POLLIN) {
            if (wl_display_dispatch(s.display) < 0) break;
        } else if (wl_display_dispatch_pending(s.display) < 0) break;
        if (watch >= 0 && (fds[1].revents & POLLIN)) {
            char events[4096] __attribute__((aligned(alignof(inotify_event))));
            while (read(watch, events, sizeof events) > 0) {}
            if (!done && access(ready.c_str(), F_OK) == 0) {
                // The desktop is drawn: the bar full for a moment, then away
                saveTime(key, now() - started);
                done = true;
                // (drawn before this one came up: nothing to cover, go at once)
                finishAt = up ? now() + 0.25 : now();
            }
        }
    }
    if (s.closed) fprintf(stderr, "zirah-wait-screen: gone, closed (a click, or the compositor closed it)\n");
    if (s.pointer) wl_pointer_destroy(s.pointer);
    if (s.layer) zwlr_layer_surface_v1_destroy(s.layer);
    if (s.toplevel) xdg_toplevel_destroy(s.toplevel);
    if (s.xdgSurface) xdg_surface_destroy(s.xdgSurface);
    if (s.surface) wl_surface_destroy(s.surface);
    wl_display_flush(s.display);
    wl_display_disconnect(s.display);
    return 0;
}

// ---- --warm-up ----------------------------------------------------------
// EGL, GBM and OpenGL ES through dlopen, so this program needs none of them
// to run (and draws nothing with them otherwise). Names and numbers as in
// EGL/egl.h, GLES2/gl2.h and gbm.h.
namespace warm {
using EGLDisplay = void *;
using EGLContext = void *;
using Fn = void (*)();
constexpr int EGL_PLATFORM_GBM_KHR = 0x31D7, EGL_OPENGL_ES_API = 0x30A0, EGL_CONTEXT_CLIENT_VERSION = 0x3098, EGL_NONE = 0x3038;
constexpr unsigned GL_FRAMEBUFFER = 0x8D40, GL_RENDERBUFFER = 0x8D41, GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_RGBA4 = 0x8056,
    GL_TEXTURE_2D = 0x0DE1, GL_RGBA = 0x1908, GL_UNSIGNED_BYTE = 0x1401, GL_TEXTURE_MIN_FILTER = 0x2801,
    GL_TEXTURE_MAG_FILTER = 0x2800, GL_LINEAR = 0x2601, GL_VERTEX_SHADER = 0x8B31, GL_FRAGMENT_SHADER = 0x8B30,
    GL_TRIANGLE_STRIP = 0x0005, GL_FLOAT = 0x1406, GL_COLOR_BUFFER_BIT = 0x4000, GL_BLEND = 0x0BE2,
    GL_ONE = 1, GL_ONE_MINUS_SRC_ALPHA = 0x0303;

// The render node of the graphics card the computer started on (boot_vga),
// else of the first card that has one
static std::string renderNode()
{
    std::string first;
    for (int i = 0; i < 16; ++i) {
        const std::string card = "/sys/class/drm/card" + std::to_string(i);
        std::string node;
        if (DIR *d = opendir((card + "/device/drm").c_str())) {
            while (dirent *e = readdir(d))
                if (!strncmp(e->d_name, "renderD", 7)) node = std::string("/dev/dri/") + e->d_name;
            closedir(d);
        }
        if (node.empty()) continue;
        if (first.empty()) first = node;
        char v = 0;
        const int fd = open((card + "/device/boot_vga").c_str(), O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            const bool boot = read(fd, &v, 1) == 1 && v == '1';
            close(fd);
            if (boot) return node;
        }
    }
    return first;
}

// After the login screen is up and waits for the password: reads the
// desktop's compositor, its plugins and the shell (what the desktop needs and
// the login screen didn't load, 37 MB) in one go, so the desktop starts at
// once after the password. On a slow USB stick Wayfire took 2 s, with a black
// screen, reading them a page at a time.
static void readFile(const std::string &path, std::vector<char> &buf, size_t &total)
{
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return;
    struct stat st{};
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        ssize_t n;
        while ((n = read(fd, buf.data(), buf.size())) > 0) total += size_t(n);
    }
    close(fd);
}

static void readDesktop()
{
    const double t0 = now();
    // The libraries' folder, from where libwayland-client was found
    Dl_info info{};
    std::string libs;
    if (dladdr(reinterpret_cast<void *>(&wl_display_connect), &info) && info.dli_fname) {
        libs = info.dli_fname;
        libs.erase(libs.rfind('/') + 1);
    }
    std::vector<std::string> files = {"/usr/bin/wayfire", "/usr/bin/zirah-shell"};
    for (const std::string &dir : {libs + "wayfire/", libs}) {
        if (libs.empty()) break;
        if (DIR *d = opendir(dir.c_str())) {
            while (dirent *e = readdir(d)) {
                const bool plugin = dir != libs && strstr(e->d_name, ".so");
                const bool wf = dir == libs && !strncmp(e->d_name, "libwf-", 6);
                if (plugin || wf) files.push_back(dir + e->d_name);
            }
            closedir(d);
        }
    }
    std::vector<char> buf(1 << 20);
    size_t total = 0;
    for (const std::string &f : files) readFile(f, buf, total);
    fprintf(stderr, "zirah-wait-screen: read the desktop's %zu files (%.1f MB) in %.2f s\n",
            files.size(), double(total) / 1e6, now() - t0);
}

static int run()
{
    const double t0 = now();
    // The card's driver may still be loading
    std::string node;
    for (int i = 0; i < 100 && (node = renderNode()).empty(); ++i) usleep(100000);
    if (node.empty()) { fprintf(stderr, "zirah-wait-screen: no graphics card to warm up\n"); return 0; }
    const int fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
    void *gbmLib = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
    void *eglLib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (fd < 0 || !gbmLib || !eglLib) { fprintf(stderr, "zirah-wait-screen: can't open %s or the graphics libraries\n", node.c_str()); return 0; }
    auto gbmCreate = reinterpret_cast<void *(*)(int)>(dlsym(gbmLib, "gbm_create_device"));
    auto getProc = reinterpret_cast<Fn (*)(const char *)>(dlsym(eglLib, "eglGetProcAddress"));
    if (!gbmCreate || !getProc) return 0;
#define WARM_FN(type, name) auto name = reinterpret_cast<type>(getProc(#name)); if (!name) return 0
    WARM_FN(EGLDisplay (*)(unsigned, void *, const intptr_t *), eglGetPlatformDisplay);
    WARM_FN(unsigned (*)(EGLDisplay, int *, int *), eglInitialize);
    WARM_FN(unsigned (*)(unsigned), eglBindAPI);
    WARM_FN(EGLContext (*)(EGLDisplay, void *, EGLContext, const int *), eglCreateContext);
    WARM_FN(unsigned (*)(EGLDisplay, void *, void *, EGLContext), eglMakeCurrent);
    WARM_FN(unsigned (*)(EGLDisplay), eglTerminate);
    void *gbm = gbmCreate(fd);
    EGLDisplay dpy = gbm ? eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, nullptr) : nullptr;
    int major = 0, minor = 0;
    if (!dpy || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "zirah-wait-screen: no EGL on %s\n", node.c_str());
        return 0;
    }
    // As wlroots: no config, no surface (EGL_KHR_no_config_context, surfaceless)
    const int attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, nullptr, nullptr, attribs);
    if (!ctx || !eglMakeCurrent(dpy, nullptr, nullptr, ctx)) { eglTerminate(dpy); return 0; }
    WARM_FN(void (*)(int, unsigned *), glGenFramebuffers);
    WARM_FN(void (*)(int, unsigned *), glGenRenderbuffers);
    WARM_FN(void (*)(unsigned, unsigned), glBindFramebuffer);
    WARM_FN(void (*)(unsigned, unsigned), glBindRenderbuffer);
    WARM_FN(void (*)(unsigned, unsigned, int, int), glRenderbufferStorage);
    WARM_FN(void (*)(unsigned, unsigned, unsigned, unsigned), glFramebufferRenderbuffer);
    WARM_FN(void (*)(int, unsigned *), glGenTextures);
    WARM_FN(void (*)(unsigned, unsigned), glBindTexture);
    WARM_FN(void (*)(unsigned, unsigned, int), glTexParameteri);
    WARM_FN(void (*)(unsigned, int, int, int, int, int, unsigned, unsigned, const void *), glTexImage2D);
    WARM_FN(unsigned (*)(unsigned), glCreateShader);
    WARM_FN(void (*)(unsigned, int, const char *const *, const int *), glShaderSource);
    WARM_FN(void (*)(unsigned), glCompileShader);
    WARM_FN(unsigned (*)(), glCreateProgram);
    WARM_FN(void (*)(unsigned, unsigned), glAttachShader);
    WARM_FN(void (*)(unsigned), glLinkProgram);
    WARM_FN(void (*)(unsigned), glUseProgram);
    WARM_FN(void (*)(unsigned, int, unsigned, unsigned char, int, const void *), glVertexAttribPointer);
    WARM_FN(void (*)(unsigned), glEnableVertexAttribArray);
    WARM_FN(void (*)(unsigned), glEnable);
    WARM_FN(void (*)(unsigned, unsigned), glBlendFunc);
    WARM_FN(void (*)(int, int, int, int), glViewport);
    WARM_FN(void (*)(float, float, float, float), glClearColor);
    WARM_FN(void (*)(unsigned), glClear);
    WARM_FN(void (*)(unsigned, int, int), glDrawArrays);
    WARM_FN(void (*)(int, int, int, int, unsigned, unsigned, void *), glReadPixels);
    WARM_FN(void (*)(), glFinish);
#undef WARM_FN
    // A window's picture drawn onto the screen's, as the compositor does it
    // (a texture on a quad, blended)
    unsigned fb = 0, rb = 0, tex = 0;
    glGenFramebuffers(1, &fb);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA4, 256, 256);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    std::vector<unsigned char> pixels(64 * 64 * 4, 200);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    static const char *vertex =
        "attribute vec2 pos;\nvarying vec2 uv;\n"
        "void main() { uv = pos; gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0); }\n";
    static const char *fragment =
        "precision mediump float;\nvarying vec2 uv;\nuniform sampler2D tex;\n"
        "void main() { gl_FragColor = texture2D(tex, uv) * 0.9; }\n";
    const unsigned vs = glCreateShader(GL_VERTEX_SHADER), fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(vs, 1, &vertex, nullptr);
    glCompileShader(vs);
    glShaderSource(fs, 1, &fragment, nullptr);
    glCompileShader(fs);
    const unsigned prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glUseProgram(prog);
    static const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, quad);
    glEnableVertexAttribArray(0);
    glViewport(0, 0, 256, 256);
    glClearColor(0.9f, 0.92f, 0.95f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    unsigned char out[4];
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
    glFinish();
    eglMakeCurrent(dpy, nullptr, nullptr, nullptr);
    eglTerminate(dpy);
    fprintf(stderr, "zirah-wait-screen: warmed up %s in %.2f s\n", node.c_str(), now() - t0);
    return 0;
}
} // namespace warm

// ---------- after signing in: the kernel's own screen ----------------------------

namespace handover
{
// The kernel's text console on the graphics' screen (fbcon), as
// zirah-plymouth-done finds it: /sys/class/vtconsole/vtconN
static std::string textConsole()
{
    DIR *d = opendir("/sys/class/vtconsole");
    if (!d) return {};
    std::string found;
    while (dirent *e = readdir(d)) {
        if (strncmp(e->d_name, "vtcon", 5)) continue;
        const std::string c = std::string("/sys/class/vtconsole/") + e->d_name;
        std::string name = readFile(c + "/name", 256);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        if (name.find("frame buffer") != std::string::npos) { found = c; break; }
    }
    closedir(d);
    return found;
}

static bool writeSmall(const std::string &path, const char *text)
{
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = write(fd, text, strlen(text)) == ssize_t(strlen(text));
    close(fd);
    return ok;
}

// The desktop wait screen's first picture (the start-up screen's, its bar
// empty, no words yet; the login screen's wait starts from the same) into the
// kernel's frame buffer, which is on the screen once a compositor has closed
// and until the next has its first picture. Only the usual 32-bit pixels
// (XRGB, as Cairo's RGB24).
static bool paint()
{
    const int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    fb_var_screeninfo var{};
    fb_fix_screeninfo fix{};
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0 || var.bits_per_pixel != 32
        || var.red.offset != 16 || var.green.offset != 8 || var.blue.offset != 0 || var.xres < 320 || var.yres < 240
        || fix.line_length < var.xres * 4 || fix.line_length % 4) {
        close(fd);
        return false;
    }
    const int w = int(var.xres), h = int(var.yres), stride = int(fix.line_length);
    std::vector<unsigned char> pixels(size_t(stride) * size_t(h));
    cairo_surface_t *target = cairo_image_surface_create_for_data(pixels.data(), CAIRO_FORMAT_RGB24, w, h, stride);
    cairo_t *cr = cairo_create(target);
    Pictures pics{picture("background.png"), picture("splash.png"), picture("bar-trough.png"), picture("bar-block.png"), picture("crest-shadow.png")};
    // (as the login screen's wait: doubled on dense screens)
    const double scale = h >= 1200 && int(var.height) > 0 && h / (var.height / 25.4) > 192 ? 2 : 1;
    const Layout l = layoutFor(pics, w, h, scale);
    paintBase(cr, pics, w, h, l);
    paintBar(cr, pics, l, 0, std::string());
    cairo_destroy(cr);
    cairo_surface_flush(target);
    cairo_surface_destroy(target);
    for (cairo_surface_t *pic : {pics.background, pics.mark, pics.trough, pics.block, pics.shade})
        if (pic) cairo_surface_destroy(pic);
    // (written, not mapped: the kernel then sends it on to the graphics itself)
    const off_t at = off_t(var.yoffset) * stride;
    const bool ok = pwrite(fd, pixels.data(), pixels.size(), at) == ssize_t(pixels.size());
    close(fd);
    return ok;
}

// The foreground terminal's mode: KD_TEXT, or KD_GRAPHICS while a compositor has the screen
static int screenMode()
{
    const int fd = open("/dev/tty0", O_RDONLY | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return -1;
    int mode = -1;
    if (ioctl(fd, KDGETMODE, &mode) < 0) mode = -1;
    close(fd);
    return mode;
}

// The terminal on the screen (1 for the login screen and the desktop), or 0
static int activeTerminal()
{
    const int fd = open("/dev/tty0", O_RDONLY | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) return 0;
    vt_stat state{};
    const int vt = ioctl(fd, VT_GETSTATE, &state) < 0 ? 0 : state.v_active;
    close(fd);
    return vt;
}

// The text console back on the screen once the next compositor has it (the
// screen went to text, or was in text already, then to graphics), at once
// when someone has gone to another terminal's text login meanwhile
// (Ctrl+Alt+F2), or after a minute whatever happened; then this process is
// done
[[noreturn]] static void giveBack(const std::string &console, bool held)
{
    const double started = now();
    const int terminal = activeTerminal();
    bool text = false;
    while (now() - started < 60) {
        const int mode = screenMode();
        if (mode == KD_TEXT) {
            text = true;
            if (terminal > 0 && activeTerminal() != terminal) break;
        } else if (text && mode == KD_GRAPHICS) {
            break;
        }
        usleep(20000);
    }
    if (held) writeSmall(console + "/bind", "1");
    // (started with fbcon=map:9, it is put on the screen here the first time
    // when the start-up's hand-over hasn't yet: zirah-console-on)
    execl("/usr/libexec/zirah/zirah-console-on", "zirah-console-on", static_cast<char *>(nullptr));
    _exit(0);
}

static int run()
{
    // Only for a person signing in, not for the login screen's own account
    const char *type = getenv("PAM_TYPE"), *user = getenv("PAM_USER");
    if (geteuid() != 0 || !type || strcmp(type, "account") || !user || !*user || !strcmp(user, "_greetd")) return 0;
    // The login screen's compositor has the screen. Its terminal is in
    // graphics mode after a log out, but in text mode on the first login
    // screen after a start-up: ending the start-up screen (plymouth quit, in
    // zirah-plymouth-done) puts it back to text while the login screen shows
    // (the release candidate's check of 0.9.10 Beta). Either way the text
    // console comes off the screen first (in text mode it would draw its
    // cursor over the picture), then the picture goes in; without the picture
    // the console goes straight back.
    const int mode = screenMode();
    if (mode != KD_GRAPHICS && mode != KD_TEXT) return 0;
    const std::string console = textConsole();
    const bool held = !console.empty() && readFile(console + "/bind", 16).compare(0, 1, "1") == 0 && writeSmall(console + "/bind", "0");
    if (!paint()) {
        if (held) writeSmall(console + "/bind", "1");
        return 0;
    }
    // The rest without holding up the login: the console comes back once the
    // desktop's compositor has the screen (the login screen's closed, the
    // screen went back to text, or was in text already, then to graphics), or
    // after a minute whatever happened (a wrong account, a session that
    // didn't start: then the login screen's own compositor takes graphics
    // again, which also brings it back)
    const pid_t child = fork();
    if (child != 0) return 0;
    setsid();
    giveBack(console, held);
}

// The person at the computer: the user of seat0's active session (logind's
// own note of it), or none
static bool atSeat(uid_t uid)
{
    const std::string seat = readFile("/run/systemd/seats/seat0", 16 << 10);
    const size_t at = seat.find("\nACTIVE_UID=");
    if (at == std::string::npos) return false;
    char *end = nullptr;
    const unsigned long active = strtoul(seat.c_str() + at + 12, &end, 10);
    return end != seat.c_str() + at + 12 && (*end == '\n' || !*end) && active == uid;
}

// Logging out: the shell asks just before it ends the session (its
// connection to zirah-leaving.socket, file descriptor 3 here: Accept=yes).
// Signing in the other way round: once the desktop's compositor has gone, the
// kernel's own screen is up until the login screen's compositor has its first
// picture, and the text console drew it black there (0.3 s in QEMU, 29 Dec
// 2026). So, while the desktop is still on the screen, the console comes off
// the kernel's screen and the picture goes in; the console comes back once the
// login screen's compositor has the screen. Only for the person at the
// computer and while a compositor has the screen (graphics mode). The answer
// is a line: 1, the picture is in (the shell ends the session then), or 0.
static int leaving()
{
    const char *fds = getenv("LISTEN_FDS");
    if (!fds || strcmp(fds, "1")) return 2;
    const int conn = 3;
    auto answer = [conn](const char *line) {
        if (write(conn, line, strlen(line)) < 0) {}
        close(conn);
    };
    ucred peer{};
    socklen_t size = sizeof peer;
    if (geteuid() != 0 || getsockopt(conn, SOL_SOCKET, SO_PEERCRED, &peer, &size) < 0 || size != sizeof peer
        || (peer.uid != 0 && !atSeat(peer.uid)) || screenMode() != KD_GRAPHICS) {
        answer("0\n");
        return 0;
    }
    const std::string console = textConsole();
    const bool held = !console.empty() && readFile(console + "/bind", 16).compare(0, 1, "1") == 0 && writeSmall(console + "/bind", "0");
    if (!paint()) {
        if (held) writeSmall(console + "/bind", "1");
        answer("0\n");
        return 0;
    }
    answer("1\n");
    giveBack(console, held);
}
} // namespace handover

int main(int argc, char **argv)
{
    mainAt = now();
    execAt = processStart();
    if (argc >= 2 && !strcmp(argv[1], "--warm-up")) return warm::run();
    if (argc >= 2 && !strcmp(argv[1], "--hand-over")) return handover::run();
    if (argc >= 2 && !strcmp(argv[1], "--leaving")) return handover::leaving();
    if (argc >= 2 && !strcmp(argv[1], "--stopped")) return stoppedStrip();
    if (argc >= 2 && !strcmp(argv[1], "--desktop")) return run(Mode::Desktop, -1, DESKTOP_READY, "wait-desktop");
    const bool welcome = argc >= 2 && !strcmp(argv[1], "--welcome");
    if (argc >= 4 && (welcome || !strcmp(argv[1], "--login")) && !strcmp(argv[2], "--")) {
        // The picture in a grandchild (so nothing is left for the login screen
        // to collect); this process becomes the login screen once the picture
        // is up, or after 3 s whatever happened, so the login screen never
        // waits on this one.
        int pipeFds[2];
        if (pipe2(pipeFds, O_CLOEXEC) == 0) {
            const pid_t child = fork();
            if (child == 0) {
                close(pipeFds[0]);
                if (fork() == 0) {
                    signal(SIGPIPE, SIG_IGN);
                    const int r = welcome ? run(Mode::Login, pipeFds[1], STARTING, "wait-welcome")
                                          : run(Mode::Login, pipeFds[1], OPENING_LOGIN, "wait-login");
                    // (whatever happened, also no compositor to show it in)
                    tellStartupScreen();
                    warm::readDesktop();
                    _exit(r);
                }
                _exit(0);
            }
            close(pipeFds[1]);
            if (child > 0) {
                waitpid(child, nullptr, 0);
                pollfd fd = {pipeFds[0], POLLIN, 0};
                poll(&fd, 1, 3000);
            }
            close(pipeFds[0]);
        }
        execvp(argv[3], argv + 3);
        perror(argv[3]);
        return 127;
    }
    fprintf(stderr, "Usage: zirah-wait-screen --login|--welcome -- PROGRAM [ARG...] | --desktop | --stopped | --hand-over | --leaving\n");
    return 2;
}
