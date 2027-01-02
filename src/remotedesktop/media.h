#pragma once
// Between this program and zirah-remote-line (src/remote/line/src/media.rs
// has the same numbers; src/remote/CONTRACT.md says what each carries): on
// the stream socket the shell made (fd 3), each message a u32 big-endian
// length (of the kind and the body), the kind, then the body.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace zrd::media
{
// From here
constexpr uint8_t kHello = 0x01;       // JSON {"width", "height", "encoder", "codec", "fps"}
constexpr uint8_t kFrame = 0x02;       // u32 frame, u8 key, then u16 count, rects (u16 x, y, w, h), H.264 (Annex B)
constexpr uint8_t kTiles = 0x03;       // u32 after, u16 count, then each u16 x, y, w, h, u32 length, PNG
constexpr uint8_t kScreen = 0x04;      // u16 width, u16 height
constexpr uint8_t kClipboard = 0x05;   // text
// The app's other windows (full screen on a computer with more screens: one
// feed each, 1…3; feed 0 is the app's own window, as above)
constexpr uint8_t kFeedFrame = 0x06;   // u8 feed, then as kFrame
constexpr uint8_t kFeedTiles = 0x07;   // u8 feed, then as kTiles
constexpr uint8_t kFeedScreen = 0x08;  // u8 feed, u16 width, u16 height
constexpr uint8_t kScreens = 0x09;     // JSON {"screens": [{"width", "height"}…], "shown": [screen of each feed…]}
constexpr uint8_t kLayoutSet = 0x25;   // JSON {"layout", "variant", "ok"}: what it types with now (for work)
constexpr uint8_t kSound = 0x26;       // one Opus packet (20 ms) of the Zirah's sound (sound.h)
constexpr uint8_t kMicState = 0x27;    // JSON {"on", "why"}: the app's microphone here, now
constexpr uint8_t kClipOut = 0x28;     // u8 what (1 text, 2 PNG), then a copy made here: for pictures (text goes as kClipboard)
constexpr uint8_t kClipSet = 0x29;     // u32 n, u8 ok: this clipboard holds the app's copy n now
// The pointer over a window's picture, for an app that shows it as its own
// (GO's second byte; CONTRACT.md "One pointer"): u8 feed, u8 what, then
//   0 none: no pointer on that screen (or the app under it hid it)
//   1 its shape: u16 width, u16 height, u16 hot spot x, y (the screen's pixels), PNG (RGBA; none: the app's own arrow)
//   2 drawn: the pictures have it drawn in (the app shows none of its own)
//   3 elsewhere: u16 x, y (the screen's pixels): not where the app put it (someone here, or an app here, moved it)
//   4 here: where the app put it again
constexpr uint8_t kPointerLook = 0x2a;
// From the line
constexpr uint8_t kLayout = 0x0a;      // JSON {"layout", "variant"}: type with the app computer's layout (for work)
constexpr uint8_t kText = 0x0b;        // UTF-8: text an input method composed there, for the shell to type
constexpr uint8_t kAsk = 0x0c;         // u8 1: the lock and power menu, for the shell to open; 2 the microphone on, 3 off
constexpr uint8_t kSoundOn = 0x0d;     // u8 1: the app takes the Zirah's sound
constexpr uint8_t kMic = 0x0e;         // a MIC datagram from the app, as it came (sound.h)
constexpr uint8_t kClipIn = 0x0f;      // u32 n, u8 what (1 text, 2 PNG), then a copy from the app (the line checked it)
constexpr uint8_t kCredit = 0x10;      // u16: frames it may make now
constexpr uint8_t kRate = 0x11;        // u32 kbit/s
constexpr uint8_t kRefresh = 0x12;     // [u8 feed]
constexpr uint8_t kMode = 0x13;        // u8: 0 sharp text, 1 smooth motion
constexpr uint8_t kView = 0x14;        // u16 width, u16 height (the app window's pixels), u16 its scale in 120ths [, u8 feed]
constexpr uint8_t kShow = 0x15;        // u8 count, then the screen each feed shows (u8, from 0: kScreens' order)
constexpr uint8_t kKey = 0x20;         // u16 Linux key code, u8 down
constexpr uint8_t kPointer = 0x21;     // i32 x, i32 y [, u8 feed]
constexpr uint8_t kButton = 0x22;      // u8 1 left, 2 middle, 3 right, 8 back, 9 forward; u8 down
constexpr uint8_t kWheel = 0x23;       // i16 dx, i16 dy, 120ths of a notch
constexpr uint8_t kClipboardIn = 0x24;  // text the app copied (on the control stream: keys after it wait for it)
constexpr uint8_t kGo = 0x30;          // u8: 1 see and use, 0 see only [, u8 1: the app shows the pointer as its own (kPointerLook)]
constexpr uint8_t kStop = 0x31;

// A message, at most: a key frame, or a 16 MiB picture copied with what goes
// before it (src/remote/line/src/wire.rs MAX_MEDIA)
constexpr size_t kMost = (16u << 20) + 65536;

// On the clipboard's socket to the shell (fd 6, see and use; the shell's
// src/shell/remoteclip.h), the same framing
namespace clip
{
constexpr uint8_t kPut = 0x01;      // to the shell: u32 n (0: text from the control stream), u8 what, the copy
constexpr uint8_t kCopied = 0x02;   // from the shell: u8 what, a copy made here
constexpr uint8_t kSet = 0x03;      // from the shell: u32 n, u8 ok: the clipboard holds it now
constexpr uint8_t kText = 1;
constexpr uint8_t kPng = 2;
}

inline void put16(std::vector<uint8_t> &v, uint16_t x) { v.push_back(uint8_t(x >> 8)); v.push_back(uint8_t(x)); }
inline void put32(std::vector<uint8_t> &v, uint32_t x)
{
    for (int s = 24; s >= 0; s -= 8) v.push_back(uint8_t(x >> s));
}
inline uint16_t get16(const uint8_t *p) { return uint16_t(p[0] << 8 | p[1]); }
inline uint32_t get32(const uint8_t *p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

struct Message
{
    uint8_t kind = 0;
    std::vector<uint8_t> body;
};

// The socket, without blocking: what's to send waits here; what came is cut into messages
class Link
{
public:
    explicit Link(int fd) : m_fd(fd) {}
    int fd() const { return m_fd; }
    void send(uint8_t kind, const std::vector<uint8_t> &body);
    void send(uint8_t kind, const std::string &body) { send(kind, std::vector<uint8_t>(body.begin(), body.end())); }
    bool flush();                   // false: gone
    bool pending() const { return !m_out.empty(); }
    size_t queued() const { return m_queued; }
    bool read(std::vector<Message> &out);   // false: gone
    bool closed() const { return m_closed; }

private:
    int m_fd;
    std::deque<std::vector<uint8_t>> m_out;
    size_t m_sent = 0, m_queued = 0;   // (of the first)
    std::vector<uint8_t> m_in;
    bool m_closed = false;
};
}
