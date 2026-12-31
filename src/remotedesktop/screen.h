#pragma once
// This computer's screen, as the compositor lets remote desktop have it
// (src/capture/gate.cpp: only when the protected shell started this program):
// its picture (wlr-screencopy, only when something changed), and a keyboard
// and a pointer of its own (virtual-keyboard, wlr-virtual-pointer).
// Its own Wayland connection, apart from Qt (which draws off screen here).
#include <algorithm>
#include <cstdint>
#include <functional>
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

class Screen
{
public:
    Screen();
    ~Screen();
    Screen(const Screen &) = delete;
    Screen &operator=(const Screen &) = delete;

    // The screens the shell named (--screens: the covered screen's twins), before connect()
    void want(const std::vector<std::string> &names);
    // The twin shown (none: not covered, this computer's own screen)
    std::string showing() const { return m_wanted.empty() ? std::string() : m_wanted.front(); }
    bool connect();             // before the walls go up
    int fd() const;
    bool canCapture() const { return m_copier != nullptr; }
    bool canType() const { return m_keyboardMaker != nullptr && m_pointerMaker != nullptr; }
    int width() const { return m_outputWidth; }     // the screen's size, in its own pixels
    int height() const { return m_outputHeight; }

    // Wayland's events: before waiting, after waiting (readable: its fd has data)
    void prepare();
    bool dispatch(bool readable);   // false: the compositor has gone

    // The next picture, once something has changed (the pointer drawn in it)
    using FrameReady = std::function<void(const Frame &)>;
    void capture(FrameReady ready, std::function<void()> failed);
    bool capturing() const { return m_frame != nullptr; }
    const Frame &latest() const { return m_latest; }

    // A keyboard and pointer of its own, for "see and use"; keymap is XKB text
    bool startInput(const std::string &keymap);
    void stopInput();     // lets go of every key and button still down
    bool hasInput() const { return m_keyboard != nullptr; }
    void key(uint32_t evdev, bool down);
    void modifiers(uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group);
    void move(int x, int y);
    void button(uint32_t button, bool down);
    void scroll(bool horizontal, double steps);   // steps: notches; + is down/right
    void flush();

    // (Wayland's listeners)
    void global(wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
    void outputGeometry(wl_output *output, int x, int y);
    void outputMode(wl_output *output, uint32_t flags, int w, int h);
    void outputName(wl_output *output, const char *name);
    void frameBuffer(uint32_t format, uint32_t width, uint32_t height, uint32_t stride);
    void frameBufferDone();
    void frameFlags(uint32_t flags);
    void frameDamage(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
    void frameReady();
    void frameFailed();

private:
    struct Buffer
    {
        int fd = -1;
        uint8_t *data = nullptr;
        size_t size = 0;
        int width = 0, height = 0, stride = 0;
        uint32_t format = 0;
        wl_buffer *buffer = nullptr;
    };
    struct Output
    {
        wl_output *output = nullptr;
        int x = 0, y = 0, width = 0, height = 0;
        std::string name;
    };
    bool makeBuffer(Buffer &b, uint32_t format, int width, int height, int stride);
    void freeBuffer(Buffer &b);
    void endFrame();
    wl_output *chosenOutput();
    uint32_t now() const;

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_shm *m_shm = nullptr;
    wl_seat *m_seat = nullptr;
    std::vector<Output> m_outputs;
    std::vector<std::string> m_wanted;
    zwlr_screencopy_manager_v1 *m_copier = nullptr;
    uint32_t m_copierVersion = 0;
    zwlr_virtual_pointer_manager_v1 *m_pointerMaker = nullptr;
    uint32_t m_pointerMakerVersion = 0;
    zwp_virtual_keyboard_manager_v1 *m_keyboardMaker = nullptr;
    zwlr_virtual_pointer_v1 *m_pointer = nullptr;
    zwp_virtual_keyboard_v1 *m_keyboard = nullptr;
    int m_outputWidth = 0, m_outputHeight = 0;

    zwlr_screencopy_frame_v1 *m_frame = nullptr;
    Buffer m_buffers[2];
    int m_next = 0;               // the buffer the next picture goes into (the other is m_latest's)
    bool m_bufferAsked = false;
    bool m_yInvert = false;
    std::vector<Rect> m_damage;
    Frame m_latest;
    FrameReady m_ready;
    std::function<void()> m_failed;

    std::set<uint32_t> m_keysDown;
    std::set<uint32_t> m_buttonsDown;
    bool m_reading = false;
};
}
