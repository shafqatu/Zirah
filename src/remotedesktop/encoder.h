#pragma once
// The screen as H.264 (Annex B) for Zirah Remote: made on NVIDIA's card where
// there is one (NVENC, through CUDA: the NVIDIA add-on), else on the graphics
// chip (VA-API: Intel's Quick Sync, through the free driver's low-power
// encoder, the older i965 driver's or the Intel video add-on's; AMD's VCN),
// else by x264 on the processor. Low delay: no B-frames, one frame out for
// each in, a key frame only when one is asked for. The speed follows the line
// (setRate): x264 takes a new one at the next frame; NVIDIA's encoder and the
// chip's take one only with a key frame, so only when it has moved far.
#include <cstdint>
#include <string>
#include <vector>

struct AVBufferRef;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace zrd
{
class H264
{
public:
    H264();
    ~H264();
    H264(const H264 &) = delete;
    H264 &operator=(const H264 &) = delete;

    // NVIDIA's card and the graphics chip, opened once, before the walls are
    // sealed (they keep them)
    bool openChip();
    // The same card and chip as another's (a second screen's pictures: opened after the walls)
    bool shareChip(const H264 &other);
    bool hasChip() const { return m_device != nullptr || m_cuda != nullptr; }
    bool hasNvidia() const { return m_cuda != nullptr; }
    std::string chipName() const { return m_chipName; }
    std::string nvidiaName() const { return m_nvidiaName; }

    // For a screen of this size; false: no H.264 here at all
    bool open(int width, int height, int fps, int kbps);
    void close();
    bool isOpen() const { return m_ctx != nullptr; }
    const char *name() const { return m_name; }   // "nvenc", "vaapi", "x264"
    std::string codec() const;                    // as WebCodecs names it: "avc1.4d002a"
    int sourceWidth() const { return m_sourceWidth; }
    int sourceHeight() const { return m_sourceHeight; }

    // kbit/s to aim for from the next frame; true: the next frame must be a key frame
    bool setRate(int kbps, int64_t nowMs);
    int rate() const { return m_kbps; }
    int fps() const { return m_fps; }
    // NVIDIA's and the chip's take a speed only now and then (setRate): the one
    // the line's share last asked for, once its turn has come (checked before
    // each frame, as the line may not ask again). True: a key frame, as setRate
    bool catchUp(int64_t nowMs);
    // What one frame gets at the speed the encoder works at now: x264 the line's
    // share frame by frame, NVIDIA's and the chip's the speed they last took
    // (three quarters of it on average), bytes
    double frameBytes() const;
    // Still at a speed well under the line's share, waiting for its turn to take it
    bool behind() const;

    // One picture (format: kBGRX or kRGBX from screen.h) as one H.264 frame
    bool encode(const uint8_t *data, int stride, uint32_t format, bool key, std::vector<uint8_t> &out);
    // The last encode() failed in the encoder (not merely no frame yet)
    bool broken() const { return m_broken; }
    // The encoder open failed mid-session: the next one (NVIDIA's → the chip's →
    // x264), at the same size and speed, the failed one not tried again
    bool fallBack();

private:
    bool openNvidia();
    bool openHardware();
    bool openSoftware();
    bool openNvidiaCard();
    bool convert(const uint8_t *data, int stride, uint32_t format);
    void rateInto(AVCodecContext *ctx) const;
    int level() const;

    AVBufferRef *m_cuda = nullptr;     // NVIDIA's card (CUDA), for NVENC
    AVBufferRef *m_device = nullptr;   // the graphics chip (VA-API)
    AVBufferRef *m_frames = nullptr;
    std::string m_chipName, m_nvidiaName;
    bool m_nvenc = false;              // the encoder open is NVIDIA's
    bool m_lowPower = false;   // Intel's low-power encoder (openChip: the one that works)
    AVCodecContext *m_ctx = nullptr;
    AVFrame *m_frame = nullptr;      // the picture in YUV 4:2:0 (NV12 for the chip)
    AVFrame *m_chipFrame = nullptr;
    AVPacket *m_packet = nullptr;
    SwsContext *m_sws = nullptr;
    uint32_t m_swsFormat = 0;
    const char *m_name = "";
    int m_width = 0, m_height = 0;   // the encoder's: the screen's, even
    int m_sourceWidth = 0, m_sourceHeight = 0, m_fps = 30;
    int m_kbps = 2500, m_openedKbps = 0;
    int64_t m_reopenedMs = 0;
    bool m_broken = false;
    // Opens of NVIDIA's and the chip's that failed: after two, or one failing
    // mid-session, not tried again (each try holds the screen back, and once the
    // walls are sealed one that failed keeps failing)
    int m_nvencFails = 0, m_vaapiFails = 0;
    int64_t m_pts = 0;
};
}
