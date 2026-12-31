#include "sound.h"

#include <opus/opus.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/uio.h>

namespace zrd
{
namespace
{
constexpr uint8_t kSpeakers = 1, kMicrophone = 2;   // the helper's kinds (soundhelper.cpp)
constexpr uint8_t kMicKind = 0x76, kTwice = 1;      // a MIC datagram (src/remote/line/src/sound.rs)
constexpr size_t kHeader = 8, kMostOpus = 1275;
constexpr int kMostSamples = 5760;                  // 120 ms: the longest an Opus packet holds
// Silence (all zeros, as PipeWire gives when nothing plays) for this long: no
// more packets until there's sound again
constexpr int kQuietAfter = 10;   // 200 ms
}

Sound::Sound(int fd) : m_fd(fd)
{
    if (m_fd < 0) return;
    int err = 0;
    m_encoder = opus_encoder_create(48000, 2, OPUS_APPLICATION_AUDIO, &err);
    if (err != OPUS_OK) m_encoder = nullptr;
    if (m_encoder) {
        opus_encoder_ctl(m_encoder, OPUS_SET_BITRATE(m_bitrate));
        opus_encoder_ctl(m_encoder, OPUS_SET_VBR(1));
        opus_encoder_ctl(m_encoder, OPUS_SET_COMPLEXITY(6));
        opus_encoder_ctl(m_encoder, OPUS_SET_INBAND_FEC(0));   // (a web page's decoder can't use Opus' own spares)
    }
    m_decoder = opus_decoder_create(48000, 1, &err);
    if (err != OPUS_OK) m_decoder = nullptr;
}

Sound::~Sound()
{
    if (m_encoder) opus_encoder_destroy(m_encoder);
    if (m_decoder) opus_decoder_destroy(m_decoder);
}

void Sound::setLineKbps(uint32_t kbps)
{
    // (with a little room either side, so it doesn't swap back and forth)
    int want = m_bitrate;
    if (kbps < 1400) want = 32000;
    else if (kbps > 1700) want = 64000;
    if (want != m_bitrate && m_encoder) opus_encoder_ctl(m_encoder, OPUS_SET_BITRATE(want));
    m_bitrate = want;
}

bool Sound::read(std::vector<std::vector<uint8_t>> &packets)
{
    if (m_fd < 0) return true;
    for (;;) {
        alignas(4) uint8_t buf[1 + 4096 * 4 + 4];
        const ssize_t n = recv(m_fd, buf, sizeof buf, MSG_DONTWAIT);
        if (n == 0) return false;
        if (n < 0) return errno == EAGAIN || errno == EINTR;
        if (buf[0] != kSpeakers || n < 5) continue;
        const size_t frames = size_t(n - 1) / 4;
        std::vector<int16_t> samples(frames * 2);
        memcpy(samples.data(), buf + 1, frames * 4);   // little-endian, as this computer
        take(samples.data(), frames, packets);
    }
}

void Sound::take(const int16_t *stereo, size_t frames, std::vector<std::vector<uint8_t>> &packets)
{
    // Not sent: nothing kept (the next sound starts afresh)
    if (!m_sending || !m_encoder) {
        m_pending.clear();
        return;
    }
    m_pending.insert(m_pending.end(), stereo, stereo + frames * 2);
    // (a second at most waits here, should the line stop taking it)
    if (m_pending.size() > size_t(48000 * 2)) m_pending.erase(m_pending.begin(), m_pending.end() - 48000 * 2);
    encode(packets);
}

void Sound::encode(std::vector<std::vector<uint8_t>> &packets)
{
    size_t at = 0;
    while (m_pending.size() - at >= size_t(kFrame * 2)) {
        const int16_t *pcm = m_pending.data() + at;
        at += kFrame * 2;
        const bool silent = std::all_of(pcm, pcm + kFrame * 2, [](int16_t s) { return s == 0; });
        m_silent = silent ? m_silent + 1 : 0;
        if (m_silent > kQuietAfter) continue;
        std::vector<uint8_t> out(kMostOpus);
        const int len = opus_encode(m_encoder, pcm, kFrame, out.data(), opus_int32(out.size()));
        if (len <= 0) continue;
        out.resize(size_t(len));
        packets.push_back(std::move(out));
    }
    m_pending.erase(m_pending.begin(), m_pending.begin() + std::ptrdiff_t(at));
}

void Sound::setMic(bool on)
{
    if (on && !m_mic && m_decoder) opus_decoder_ctl(m_decoder, OPUS_RESET_STATE);
    m_mic = on;
    m_last = 0;
}

void Sound::decoded(const int16_t *pcm, int samples)
{
    if (samples <= 0) return;
    if (heard) {
        heard->insert(heard->end(), pcm, pcm + samples);
        return;
    }
    if (m_fd < 0) return;
    static const uint8_t kind = kMicrophone;
    for (int at = 0; at < samples;) {
        const int n = std::min(samples - at, 4096);
        iovec io[2] = {{const_cast<uint8_t *>(&kind), 1}, {const_cast<int16_t *>(pcm + at), size_t(n) * 2}};
        msghdr m{};
        m.msg_iov = io;
        m.msg_iovlen = 2;
        if (sendmsg(m_fd, &m, MSG_DONTWAIT | MSG_NOSIGNAL) < 0) return;   // (the helper is behind: these go)
        at += n;
    }
}

void Sound::decode(const uint8_t *opus, size_t n)
{
    int16_t pcm[kMostSamples];
    const int got = opus ? opus_decode(m_decoder, opus, opus_int32(n), pcm, kMostSamples, 0)
                         : opus_decode(m_decoder, nullptr, 0, pcm, kFrame, 0);   // (lost: Opus makes 20 ms up)
    decoded(pcm, got);
}

void Sound::micDatagram(const uint8_t *d, size_t n)
{
    if (!m_mic || !m_decoder || n < kHeader + 1 || d[0] != kMicKind || (d[1] & ~kTwice) != 0) return;
    const size_t len = size_t(d[2]) << 8 | d[3];
    const uint32_t number = uint32_t(d[4]) << 24 | uint32_t(d[5]) << 16 | uint32_t(d[6]) << 8 | d[7];
    const uint8_t *rest = d + kHeader;
    const size_t restLen = n - kHeader;
    if (number == 0 || len == 0 || len > kMostOpus || len > restLen) return;
    const bool twice = d[1] & kTwice;
    const size_t beforeLen = restLen - len;
    if ((twice && (beforeLen == 0 || beforeLen > kMostOpus)) || (!twice && beforeLen != 0)) return;
    // Late (one that came after it was given up on) or the same again: not used
    if (m_last && int32_t(number - m_last) <= 0) return;
    if (m_last) {
        const uint32_t lost = number - m_last - 1;
        if (lost == 1 && twice) {
            decode(rest + len, beforeLen);   // the one before, from its copy
        } else if (lost >= 1 && lost <= 3) {
            for (uint32_t i = 0; i < lost; ++i) decode(nullptr, 0);
        }
        // (more lost than that: a gap; the helper waits for 60 ms again)
    }
    m_last = number;
    decode(rest, len);
}
}
