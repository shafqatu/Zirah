#pragma once
// The screen as H.264 (Annex B) for Zirah Remote: made on the graphics chip
// where it can (VA-API: Intel's Quick Sync with the Intel video add-on, AMD's
// VCN), else by x264 on the processor. Low delay: no B-frames, one frame out
// for each in, a key frame only when one is asked for. The speed follows the
// line (setRate): x264 takes a new one at the next frame; the chip's encoder
// is made again when it has moved far (and then starts with a key frame).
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

    // The graphics chip, opened once, before the walls go up (they keep it)
    bool openChip();
    // The same chip as another's (a second screen's pictures: opened after the walls)
    bool shareChip(const H264 &other);
    bool hasChip() const { return m_device != nullptr; }
    std::string chipName() const { return m_chipName; }

    // For a screen of this size; false: no H.264 here at all
    bool open(int width, int height, int fps, int kbps);
    void close();
    bool isOpen() const { return m_ctx != nullptr; }
    const char *name() const { return m_name; }   // "vaapi", "x264"
    std::string codec() const;                    // as WebCodecs names it: "avc1.4d002a"
    int sourceWidth() const { return m_sourceWidth; }
    int sourceHeight() const { return m_sourceHeight; }

    // kbit/s to aim for from the next frame; true: the next frame must be a key frame
    bool setRate(int kbps, int64_t nowMs);
    int rate() const { return m_kbps; }

    // One picture (format: kBGRX or kRGBX from screen.h) as one H.264 frame
    bool encode(const uint8_t *data, int stride, uint32_t format, bool key, std::vector<uint8_t> &out);

private:
    bool openHardware();
    bool openSoftware();
    bool convert(const uint8_t *data, int stride, uint32_t format);
    void rateInto(AVCodecContext *ctx) const;
    int level() const;

    AVBufferRef *m_device = nullptr;
    AVBufferRef *m_frames = nullptr;
    std::string m_chipName;
    AVCodecContext *m_ctx = nullptr;
    AVFrame *m_frame = nullptr;      // the picture in YUV 4:2:0 (NV12 for the chip)
    AVFrame *m_chipFrame = nullptr;
    AVPacket *m_packet = nullptr;
    SwsContext *m_sws = nullptr;
    uint32_t m_swsFormat = 0;
    const char *m_name = "";
    int m_width = 0, m_height = 0, m_sourceWidth = 0, m_sourceHeight = 0, m_fps = 30;
    int m_kbps = 2500, m_openedKbps = 0;
    int64_t m_reopenedMs = 0;
    int64_t m_pts = 0;
};
}
