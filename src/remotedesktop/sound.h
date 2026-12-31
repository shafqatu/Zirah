#pragma once
// The screen's program's part of the sound (src/remote/CONTRACT.md "Sound and
// the microphone"): Opus, both ways, between the sound helper
// (zirah-remote-sound, soundhelper.cpp: plain samples on fd 5) and the line.
//
//   the Zirah's sound   samples from the helper → Opus packets of 20 ms, 48 kHz,
//                       two channels, 64 kbit/s (32 on a line under 1.5 Mbit/s),
//                       only once the line said the app takes it (SOUND), and
//                       none while it's silent
//   the app's mic       the app's MIC datagrams (sound.rs) → samples to the
//                       helper, one channel, only while the shell said it's on:
//                       a packet lost alone comes from the copy in the next
//                       datagram; up to three lost, Opus fills them in
//
// The decoder is here, behind this program's walls, so the helper (which holds
// PipeWire) never reads anything the other computer made.
#include <cstddef>
#include <cstdint>
#include <vector>

struct OpusEncoder;
struct OpusDecoder;

namespace zrd
{
class Sound
{
public:
    explicit Sound(int fd);   // -1: no sound for this connection (see only)
    ~Sound();
    Sound(const Sound &) = delete;
    Sound &operator=(const Sound &) = delete;

    int fd() const { return m_fd; }
    bool open() const { return m_fd >= 0 && m_encoder && m_decoder; }

    // The line's word: the app takes the sound
    void setSending(bool on) { m_sending = on; }
    bool sending() const { return m_sending; }
    // The line's speed (kbit/s): 32 kbit/s for the sound under 1.5 Mbit/s
    void setLineKbps(uint32_t kbps);
    int bitrate() const { return m_bitrate; }

    // What came from the helper; the Opus packets to send (20 ms each). False: the helper has gone
    bool read(std::vector<std::vector<uint8_t>> &packets);
    // The same from samples given here (the tests)
    void take(const int16_t *stereo, size_t frames, std::vector<std::vector<uint8_t>> &packets);

    // The shell's word: the app's microphone is on (or off)
    void setMic(bool on);
    bool mic() const { return m_mic; }
    // A MIC datagram (sound.rs) the line passed on: decoded and given to the helper while it's on
    void micDatagram(const uint8_t *d, size_t n);
    // (the tests) the samples it would give the helper, not sent
    std::vector<int16_t> *heard = nullptr;

    static constexpr int kFrame = 960;   // 20 ms at 48 kHz

private:
    void encode(std::vector<std::vector<uint8_t>> &packets);
    void decoded(const int16_t *pcm, int samples);
    void decode(const uint8_t *opus, size_t n);

    int m_fd;
    OpusEncoder *m_encoder = nullptr;
    OpusDecoder *m_decoder = nullptr;
    bool m_sending = false, m_mic = false;
    int m_bitrate = 64000;
    std::vector<int16_t> m_pending;   // samples (two channels) not yet a whole 20 ms
    int m_silent = 0;                 // 20 ms pieces of silence in a row
    uint32_t m_last = 0;              // the last microphone packet's number
};
}
