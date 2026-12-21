// SPDX-License-Identifier: MIT
// Copyright (c) 2026 the Zirah project. MIT, not Zirah's GPL, so it may load
// Fraunhofer's libfdk-aac (the "aac" add-on): src/earbuds/mic/LICENSE.mit
#pragma once
// The AirPods' own microphone sound, taken apart: AAC-ELD, one channel, 480
// samples a piece at 64 000 a second (their header says 48 000). Fraunhofer's
// AAC library does the work, and only when the person added it: it comes with
// the "aac" add-on (mkosi/addons/aac; Debian's non-free libfdk-aac2t64, whose
// licence gives no patent rights). Nothing in the image itself reads AAC-ELD
// (the legal check of 21 Dec 2026). Without it this program says so and ends,
// and the service keeps the AirPods' microphone in headset mode. It's loaded
// while running, so building Zirah needs nothing non-free. This program has no
// network and no files, so bytes made to trip it reach nothing (AppArmor:
// zirah.earbuds, zirah-earbuds-mic).
#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace earbuds
{
constexpr int kVoiceRate = 64000;
// The library's file, as the add-on puts it in /usr/lib/<the chip's folder>
constexpr const char *kAacLibrary = "libfdk-aac.so.2";

class Voice
{
  public:
    Voice()
    {
        m_lib = dlopen(kAacLibrary, RTLD_NOW | RTLD_LOCAL);
        if (!m_lib) return;
        // Its decoder, as its aacdecoder_lib.h has it (libfdk-aac 2.0: 16-bit samples)
        m_open = reinterpret_cast<Open>(dlsym(m_lib, "aacDecoder_Open"));
        m_config = reinterpret_cast<Config>(dlsym(m_lib, "aacDecoder_ConfigRaw"));
        m_fill = reinterpret_cast<Fill>(dlsym(m_lib, "aacDecoder_Fill"));
        m_decode = reinterpret_cast<Decode>(dlsym(m_lib, "aacDecoder_DecodeFrame"));
        m_info = reinterpret_cast<Info>(dlsym(m_lib, "aacDecoder_GetStreamInfo"));
        m_close = reinterpret_cast<Close>(dlsym(m_lib, "aacDecoder_Close"));
        if (!m_open || !m_config || !m_fill || !m_decode || !m_info || !m_close) return;
        m_d = m_open(0 /* TT_MP4_RAW: bare pieces */, 1);
        if (!m_d) return;
        // What the AirPods send is always this and never said: AAC-ELD, 480 samples, one channel
        uint8_t header[4] = {0xf8, 0xe6, 0x30, 0x00};
        uint8_t *conf[1] = {header};
        const unsigned length[1] = {sizeof header};
        m_ok = m_config(m_d, conf, length) == 0;
    }
    ~Voice()
    {
        if (m_d) m_close(m_d);
        if (m_lib) dlclose(m_lib);
    }
    Voice(const Voice &) = delete;
    Voice &operator=(const Voice &) = delete;
    bool ok() const { return m_ok; }

    /** One piece → its samples, appended to @out. A piece that can't be read becomes a moment of silence */
    void piece(const uint8_t *data, int size, std::vector<float> &out)
    {
        const size_t before = out.size();
        if (m_ok && size > 0 && size <= 4096) {
            m_in.assign(data, data + size);
            uint8_t *buffer[1] = {m_in.data()};
            const unsigned length[1] = {unsigned(size)};
            unsigned left = unsigned(size);
            if (m_fill(m_d, buffer, length, &left) == 0
                && m_decode(m_d, m_pcm, int(sizeof m_pcm / sizeof m_pcm[0]), 0) == 0) {
                const StreamInfo *i = m_info(m_d);
                const int n = i ? i->frameSize * std::max(1, i->numChannels) : 0;
                if (i && i->frameSize > 0 && i->frameSize <= 2048 && n <= int(sizeof m_pcm / sizeof m_pcm[0]))
                    for (int k = 0; k < i->frameSize; ++k) out.push_back(level(m_pcm[k * std::max(1, i->numChannels)] / 32768.0f));
            }
        }
        if (out.size() == before) out.resize(before + 480, 0.0f);
    }

  private:
    // The first fields of its CStreamInfo, the same in every version
    struct StreamInfo { int sampleRate, frameSize, numChannels; };
    using Handle = void *;
    using Open = Handle (*)(int, unsigned);
    using Config = int (*)(Handle, uint8_t **, const unsigned *);
    using Fill = int (*)(Handle, uint8_t **, const unsigned *, unsigned *);
    using Decode = int (*)(Handle, int16_t *, int, unsigned);
    using Info = const StreamInfo *(*)(Handle);
    using Close = void (*)(Handle);

    // Their microphones are quiet: four times louder, and what would be too
    // loud then is bent, not cut
    static float level(float v)
    {
        if (!std::isfinite(v)) return 0;
        v *= 4.0f;
        const float a = std::fabs(v);
        if (a <= 0.7f) return v;
        return std::copysign(0.7f + 0.29f * std::tanh((a - 0.7f) / 0.29f), v);
    }
    void *m_lib = nullptr;
    Open m_open = nullptr;
    Config m_config = nullptr;
    Fill m_fill = nullptr;
    Decode m_decode = nullptr;
    Info m_info = nullptr;
    Close m_close = nullptr;
    Handle m_d = nullptr;
    std::vector<uint8_t> m_in;
    int16_t m_pcm[8 * 2048] = {};
    bool m_ok = false;
};

// Between the sound that comes in bursts over Bluetooth and the app that takes
// it at its own pace: 85 ms are kept ready. The two clocks are never quite the
// same, so it's played a hair faster or slower, which nobody hears, instead of
// a piece being dropped now and then. One side writes, one reads, no locks.
class Ring
{
  public:
    static constexpr uint32_t kSize = 1 << 15, kReady = 5440;

    void write(const std::vector<float> &in)
    {
        const uint32_t w = m_w.load(std::memory_order_relaxed), r = m_r.load(std::memory_order_acquire);
        const uint32_t n = std::min<uint32_t>(uint32_t(in.size()), kSize - 2 - (w - r));
        for (uint32_t i = 0; i < n; ++i) m_s[(w + i) % kSize] = in[i];
        m_w.store(w + n, std::memory_order_release);
    }
    /** Fills @out; silence while too little is there */
    void read(float *out, uint32_t n)
    {
        const uint32_t w = m_w.load(std::memory_order_acquire);
        uint32_t r = m_r.load(std::memory_order_relaxed);
        uint32_t have = w - r;
        if (m_clear.exchange(false)) { r = w; have = 0; m_at = 0; m_playing = false; }
        // Far too much (the app stood still): back to what's kept
        if (have > kReady * 4) { r = w - kReady; have = kReady; m_at = 0; }
        if (!m_playing && have >= kReady) m_playing = true;
        const double ahead = (double(have) - kReady) / kReady;
        const double step = 1.0 + std::clamp(ahead * 0.004, -0.004, 0.004);
        for (uint32_t i = 0; i < n; ++i) {
            if (!m_playing || w - r < 2) { m_playing = false; out[i] = 0; continue; }
            const float a = m_s[r % kSize], b = m_s[(r + 1) % kSize];
            out[i] = a + (b - a) * float(m_at);
            m_at += step;
            const auto whole = uint32_t(m_at);
            m_at -= whole;
            r += std::min(whole, w - r - 1);
        }
        m_r.store(r, std::memory_order_release);
    }
    /** What's left is old: the next read starts anew */
    void clear() { m_clear = true; }
    uint32_t waiting() const { return m_w.load() - m_r.load(); }

  private:
    float m_s[kSize] = {};
    std::atomic<uint32_t> m_w{0}, m_r{0};
    std::atomic<bool> m_clear{false};
    double m_at = 0;
    bool m_playing = false;
};
}
