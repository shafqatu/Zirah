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
// From the line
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
constexpr uint8_t kClipboardIn = 0x24;
constexpr uint8_t kGo = 0x30;          // u8: 1 see and use, 0 see only
constexpr uint8_t kStop = 0x31;

constexpr size_t kMost = 16u << 20;    // a message, at most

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
