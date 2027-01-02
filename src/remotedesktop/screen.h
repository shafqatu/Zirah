#pragma once
// This computer's screens, as the compositor lets remote desktop have them
// (src/capture/gate.cpp: only when the protected shell started this program):
// their pictures (wlr-screencopy, only when something changed), and a
// keyboard and a pointer of its own (virtual-keyboard, wlr-virtual-pointer),
// the pointer placed by where each screen is in the desktop (xdg-output,
// place.h). Its own Wayland connection, apart from Qt (which draws off screen here).
// The pointer's picture and place (zirah-pointer-v1, the capture plugin's),
// while the other computer shows the pointer as its own: then the pictures
// are taken without it.
#include "place.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

struct wl_display;
struct wl_registry;
struct wl_shm;
struct wl_seat;
struct wl_output;
struct wl_buffer;
struct zwlr_screencopy_manager_v1;
struct zwlr_screencopy_frame_v1;
struct zwlr_virtual_pointer_manager_v1;
struct zwlr_virtual_pointer_v1;
struct zwp_virtual_keyboard_manager_v1;
struct zwp_virtual_keyboard_v1;
struct zxdg_output_manager_v1;
struct zxdg_output_v1;
struct zirah_pointer_manager_v1;
struct zirah_pointer_v1;

namespace zrd
{
struct Rect
{
    int x = 0, y = 0, w = 0, h = 0;
    bool empty() const { return w <= 0 || h <= 0; }
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    Rect clipped(int width, int height) const
    {
        Rect r;
        r.x = std::clamp(x, 0, width);
        r.y = std::clamp(y, 0, height);
        r.w = std::clamp(x + w, 0, width) - r.x;
        r.h = std::clamp(y + h, 0, height) - r.y;
        return r;
    }
};

// How a picture's bytes are in memory
constexpr uint32_t kBGRX = 1;   // Wayland's XRGB8888
constexpr uint32_t kRGBX = 2;   // XBGR8888

// A picture of the screen: BGRX, the frame's own memory (valid until the next one's ready)
struct Frame
{
    const uint8_t *data = nullptr;
    int width = 0, height = 0, stride = 0;
    uint32_t format = 0;          // kBGRX or kRGBX
    std::vector<Rect> damage;     // what changed since the frame before
};

// The pointer on one of the screens, as the compositor says (zirah-pointer-v1)
struct PointerLook
{
    bool shown = false;          // a pointer on this screen now, with a picture
    bool drawn = false;          // the screen's pictures have it drawn in, whatever is asked
    std::vector<uint8_t> png;    // its picture (RGBA), while shown
    int width = 0, height = 0;   // its size on the screen, in the screen's pixels
    int hotX = 0, hotY = 0;      // its hot spot, in those
    int scale = 120;             // the screen's scale, in 120ths
    int x = -1, y = -1;          // where the hot spot is, in the screen's pixels (-1: not said)
    uint32_t number = 0;         // one more at each change of shown, drawn or the picture
};

// One of the screens the other computer may see: the covered screen's twins
// (--screens), else this computer's own, left to right
struct ScreenInfo
{
    std::string name;
    int width = 0, height = 0;   // its own pixels
    bool operator==(const ScreenInfo &o) const { return name == o.name && width == o.width && height == o.height; }
};

class Screen
{
public:
    Screen();
    ~Screen();
    Screen(const Screen &) = delete;
    Screen &operator=(const Screen &) = delete;

    // The screens the shell named (--screens: the covered screen's twins), before connect(),
    // and again when it names them again (a screen plugged in while covered: a twin more)
    void want(const std::vector<std::string> &names);
    bool covered() const { return !m_wanted.empty(); }
    bool connect();             // before the walls go up
    int fd() const;
    bool canCapture() const { return m_copier != nullptr; }
    bool canType() const { return m_keyboardMaker != nullptr && m_pointerMaker != nullptr; }
    bool canPlace() const { return m_placer != nullptr; }   // where each screen is (xdg-output)
    bool canWatchPointer() const { return m_pointerWatch != nullptr; }   // the pointer's picture (zirah-pointer-v1)
    int width() const;          // the first screen's size, in its own pixels
    int height() const;

    // The screens the other computer may see, in their order; changed():
    // since it was asked last (a screen came or went, or has another size)
    std::vector<ScreenInfo> screens() const;
    bool changed();
    bool has(const std::string &name) const;

    // Wayland's events: before waiting, after waiting (readable: its fd has data)
    void prepare();
    bool dispatch(bool readable);   // false: the compositor has gone

    // The next picture of that screen for that feed (the app's window: 0 the
    // first, more in full screen on a computer with more screens), once
    // something has changed there (the pointer drawn in it). One at a time a
    // feed; each has its own two buffers
    using FrameReady = std::function<void(const Frame &)>;
    // whole: the screen as it is now, not waiting for it to change (a window's
    // first picture of a screen: the compositor's damage for this client
    // counts from its last copy of that screen, long ago or never)
    void capture(int feed, const std::string &screen, FrameReady ready, std::function<void()> failed, bool whole = false);
    bool capturing(int feed) const;
    void cancel(int feed);               // the picture asked for: not wanted any more
    void forget(int feed);               // that feed has gone: its memory too
    const Frame &latest(int feed) const;
    // The pictures asked for from now on: with the pointer drawn in (as
    // always), or without it (the other computer shows it as its own)
    void setPointerIn(bool in) { m_pointerIn = in; }

    // The pointer's picture and place on every screen, while on (at its
    // first: each screen says it at once); none while off. leaveOut: the app
    // shows the pointer as its own, so the covered screen's twins leave it
    // out of their frames (while no other watcher of a twin keeps it in)
    void watchPointer(bool on, bool leaveOut = true);
    const PointerLook *pointerLook(const std::string &screen) const;
    // Where move() put the pointer last: that screen's pixels, and when (ms, std::chrono::steady_clock; 0: never)
    struct Moved
    {
        std::string screen;
        int x = 0, y = 0;
        int64_t at = 0;
    };
    const Moved &lastMove() const { return m_moved; }

    // A keyboard and a pointer of its own, for "see and use"; keymap is XKB text
    bool startInput(const std::string &keymap);
    void stopInput();     // lets go of every key and button still down
    void releaseKeys();   // lets go of every key still down (the keyboard stays)
    // Another layout for its keyboard (the app computer's): its keys let go first
    bool setKeymap(const std::string &keymap);
    bool hasInput() const { return m_keyboard != nullptr; }
    /** False when nothing changed (a key already down, or one not down let go) */
    bool key(uint32_t evdev, bool down);
    void modifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group);
    // On that screen, in a picture of w × h (its own pixels when none came yet),
    // never off it. With more than one screen in the desktop and no word where
    // they are (no xdg-output): nowhere
    // (false: not moved: that screen isn't known, or where it is in the desktop)
    bool move(const std::string &screen, int x, int y, int w, int h);
    void button(uint32_t button, bool down);      // where the pointer is
    void scroll(bool horizontal, double steps);   // steps: notches; + is down/right
    void flush();

    // (Wayland's listeners)
    void global(wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
    void globalRemoved(uint32_t name);
    void outputMode(wl_output *output, uint32_t flags, int w, int h);
    void outputName(wl_output *output, const char *name);
    void outputPlace(zxdg_output_v1 *xdg, int x, int y, bool size);
    void pointerShape(zirah_pointer_v1 *p, int fd, uint32_t w, uint32_t h, uint32_t sw, uint32_t sh, int hx, int hy, uint32_t scale);
    void pointerHidden(zirah_pointer_v1 *p);
    void pointerDrawn(zirah_pointer_v1 *p, bool drawn);
    void pointerAt(zirah_pointer_v1 *p, int x, int y);
    struct Shot;
    void frameBuffer(Shot &s, uint32_t format, uint32_t width, uint32_t height, uint32_t stride);
    void frameBufferDone(Shot &s);
    void frameFlags(Shot &s, uint32_t flags);
    void frameDamage(Shot &s, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
    void frameReady(Shot &s);
    void frameFailed(Shot &s);

    struct Buffer
    {
        int fd = -1;
        uint8_t *data = nullptr;
        size_t size = 0;
        int width = 0, height = 0, stride = 0;
        uint32_t format = 0;
        wl_buffer *buffer = nullptr;
    };
    // One feed's pictures
    struct Shot
    {
        Screen *screen = nullptr;
        zwlr_screencopy_frame_v1 *frame = nullptr;
        Buffer buffers[2];
        int next = 0;               // the buffer the next picture goes into (the other is latest's)
        bool bufferAsked = false, yInvert = false, whole = false;
        std::vector<Rect> damage;
        Frame latest;
        FrameReady ready;
        std::function<void()> failed;
    };

private:
    struct Output
    {
        wl_output *output = nullptr;
        zxdg_output_v1 *xdg = nullptr;
        uint32_t global = 0;
        int width = 0, height = 0;    // its own pixels
        // Where it is in the desktop, in points (xdg-output; wl_output's own
        // position is always 0, 0 from wlroots)
        Place place;
        bool placed = false, sized = false;
        std::string name;
        zirah_pointer_v1 *pointer = nullptr;   // (while watchPointer is on)
        PointerLook look;
    };
    void watch(Output &o);
    Output *outputOf(zirah_pointer_v1 *p);
    bool makeBuffer(Buffer &b, uint32_t format, int width, int height, int stride);
    void freeBuffer(Buffer &b);
    void endFrame(Shot &s);
    Shot &shot(int feed);
    const Output *output(const std::string &name) const;
    void place(Output &o);
    std::optional<Place> placeOf(const Output &o) const;
    uint32_t now() const;

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_shm *m_shm = nullptr;
    wl_seat *m_seat = nullptr;
    std::vector<Output> m_outputs;
    std::vector<std::string> m_wanted;
    std::vector<ScreenInfo> m_told;   // screens() when changed() was asked last
    zwlr_screencopy_manager_v1 *m_copier = nullptr;
    uint32_t m_copierVersion = 0;
    zwlr_virtual_pointer_manager_v1 *m_pointerMaker = nullptr;
    uint32_t m_pointerMakerVersion = 0;
    zwp_virtual_keyboard_manager_v1 *m_keyboardMaker = nullptr;
    zwp_virtual_keyboard_v1 *m_keyboard = nullptr;
    zwlr_virtual_pointer_v1 *m_pointer = nullptr;   // the desktop's (made at its first move)
    zxdg_output_manager_v1 *m_placer = nullptr;
    zirah_pointer_manager_v1 *m_pointerWatch = nullptr;
    bool m_watching = false, m_leaveOut = true;
    bool m_pointerIn = true;
    Moved m_moved;
    std::vector<std::unique_ptr<Shot>> m_shots;   // a feed's

    std::set<uint32_t> m_keysDown;
    std::set<uint32_t> m_buttonsDown;
    bool m_reading = false;
};
}
