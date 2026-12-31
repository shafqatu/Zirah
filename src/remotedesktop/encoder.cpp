#include "encoder.h"
#include "screen.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace zrd
{
namespace
{
int align16(int v) { return (v + 15) & ~15; }
}

H264::H264() = default;

H264::~H264()
{
    close();
    if (m_device) av_buffer_unref(&m_device);
}

bool H264::openChip()
{
    if (m_device) return true;
    for (int n = 128; n < 136; ++n) {
        const std::string node = "/dev/dri/renderD" + std::to_string(n);
        if (access(node.c_str(), R_OK | W_OK) != 0) continue;
        AVBufferRef *dev = nullptr;
        if (av_hwdevice_ctx_create(&dev, AV_HWDEVICE_TYPE_VAAPI, node.c_str(), nullptr, 0) == 0) {
            m_device = dev;
            m_chipName = node;
            return true;
        }
    }
    return false;
}

bool H264::shareChip(const H264 &other)
{
    if (m_device || !other.m_device) return m_device != nullptr;
    m_device = av_buffer_ref(other.m_device);
    m_chipName = other.m_chipName;
    return m_device != nullptr;
}

int H264::level() const
{
    // H.264's levels by the pictures a second they carry (Table A-1)
    const double mbs = double(m_width / 16) * double(m_height / 16) * m_fps;
    if (mbs <= 245760 && m_width * m_height <= 8192 * 256) return 42;   // 1080p60
    if (mbs <= 589824) return 51;                                       // 4K30
    return 52;
}

std::string H264::codec() const
{
    // avc1. profile, constraints, level (Main: 4d)
    char s[16];
    snprintf(s, sizeof s, "avc1.4d00%02x", level());
    return s;
}

void H264::rateInto(AVCodecContext *ctx) const
{
    const int64_t rate = int64_t(m_kbps) * 1000;
    ctx->rc_max_rate = rate;
    // Two frames' worth: no queue builds up in the encoder either
    ctx->rc_buffer_size = int(std::max<int64_t>(rate * 2 / std::max(m_fps, 1), 64000));
}

bool H264::open(int width, int height, int fps, int kbps)
{
    close();
    m_sourceWidth = width;
    m_sourceHeight = height;
    m_width = align16(width);
    m_height = align16(height);
    m_fps = std::clamp(fps, 5, 60);
    m_kbps = std::clamp(kbps, 150, 40000);
    m_pts = 0;
    m_packet = av_packet_alloc();
    const char *only = getenv("ZIRAH_RD_ENCODER");   // tests: "x264" or "vaapi"
    if (m_device && (!only || strcmp(only, "vaapi") == 0) && openHardware()) return true;
    if (!only || strcmp(only, "x264") == 0) {
        if (openSoftware()) return true;
    }
    close();
    return false;
}

bool H264::openHardware()
{
    const AVCodec *codec = avcodec_find_encoder_by_name("h264_vaapi");
    if (!codec) return false;
    m_frames = av_hwframe_ctx_alloc(m_device);
    if (!m_frames) return false;
    auto *fc = reinterpret_cast<AVHWFramesContext *>(m_frames->data);
    fc->format = AV_PIX_FMT_VAAPI;
    fc->sw_format = AV_PIX_FMT_NV12;
    fc->width = m_width;
    fc->height = m_height;
    fc->initial_pool_size = 4;
    if (av_hwframe_ctx_init(m_frames) < 0) {
        av_buffer_unref(&m_frames);
        return false;
    }
    m_ctx = avcodec_alloc_context3(codec);
    m_ctx->width = m_width;
    m_ctx->height = m_height;
    m_ctx->time_base = AVRational{1, 1000};
    m_ctx->framerate = AVRational{m_fps, 1};
    m_ctx->pix_fmt = AV_PIX_FMT_VAAPI;
    m_ctx->hw_frames_ctx = av_buffer_ref(m_frames);
    m_ctx->profile = AV_PROFILE_H264_MAIN;
    m_ctx->level = level();
    m_ctx->max_b_frames = 0;
    m_ctx->gop_size = 1 << 20;   // a key frame when one is asked for
    m_ctx->colorspace = AVCOL_SPC_BT709;
    m_ctx->color_primaries = AVCOL_PRI_BT709;
    m_ctx->color_trc = AVCOL_TRC_BT709;
    m_ctx->color_range = AVCOL_RANGE_MPEG;
    rateInto(m_ctx);
    m_ctx->bit_rate = m_ctx->rc_max_rate * 3 / 4;
    m_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    av_opt_set(m_ctx->priv_data, "rc_mode", "VBR", 0);
    av_opt_set_int(m_ctx->priv_data, "async_depth", 1, 0);   // each frame out before the next goes in
    av_opt_set_int(m_ctx->priv_data, "sei", 0, 0);
    av_opt_set_int(m_ctx->priv_data, "aud", 0, 0);
    if (avcodec_open2(m_ctx, codec, nullptr) < 0) {
        avcodec_free_context(&m_ctx);
        av_buffer_unref(&m_frames);
        return false;
    }
    m_frame = av_frame_alloc();
    m_frame->format = AV_PIX_FMT_NV12;
    m_frame->width = m_width;
    m_frame->height = m_height;
    m_chipFrame = av_frame_alloc();
    if (av_frame_get_buffer(m_frame, 64) < 0) return false;
    // The edges past the screen's own size: black
    memset(m_frame->data[0], 16, size_t(m_frame->linesize[0]) * size_t(m_height));
    memset(m_frame->data[1], 128, size_t(m_frame->linesize[1]) * size_t(m_height / 2));
    m_name = "vaapi";
    m_openedKbps = m_kbps;
    return true;
}

bool H264::openSoftware()
{
    const AVCodec *codec = avcodec_find_encoder_by_name("libx264");
    if (!codec) return false;
    m_ctx = avcodec_alloc_context3(codec);
    m_ctx->width = m_width;
    m_ctx->height = m_height;
    m_ctx->time_base = AVRational{1, 1000};
    m_ctx->framerate = AVRational{m_fps, 1};
    m_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    m_ctx->max_b_frames = 0;
    m_ctx->gop_size = 1 << 20;
    m_ctx->level = level();
    m_ctx->colorspace = AVCOL_SPC_BT709;
    m_ctx->color_primaries = AVCOL_PRI_BT709;
    m_ctx->color_trc = AVCOL_TRC_BT709;
    m_ctx->color_range = AVCOL_RANGE_MPEG;
    rateInto(m_ctx);
    m_ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    // Its own threads share each frame (slices), so no frame waits for another
    m_ctx->thread_count = int(std::clamp(sysconf(_SC_NPROCESSORS_ONLN), 1L, 4L));
    m_ctx->thread_type = FF_THREAD_SLICE;
    av_opt_set(m_ctx->priv_data, "preset", "superfast", 0);
    av_opt_set(m_ctx->priv_data, "tune", "zerolatency", 0);
    av_opt_set(m_ctx->priv_data, "profile", "main", 0);
    // As good as the line lets it (the speed caps it, frame by frame)
    av_opt_set(m_ctx->priv_data, "crf", "21", 0);
    av_opt_set_int(m_ctx->priv_data, "forced-idr", 1, 0);
    av_opt_set(m_ctx->priv_data, "x264-params", "keyint=infinite:scenecut=0:repeat-headers=1:aud=0", 0);
    if (avcodec_open2(m_ctx, codec, nullptr) < 0) {
        avcodec_free_context(&m_ctx);
        return false;
    }
    m_frame = av_frame_alloc();
    m_frame->format = AV_PIX_FMT_YUV420P;
    m_frame->width = m_width;
    m_frame->height = m_height;
    if (av_frame_get_buffer(m_frame, 64) < 0) return false;
    memset(m_frame->data[0], 16, size_t(m_frame->linesize[0]) * size_t(m_height));
    memset(m_frame->data[1], 128, size_t(m_frame->linesize[1]) * size_t(m_height / 2));
    memset(m_frame->data[2], 128, size_t(m_frame->linesize[2]) * size_t(m_height / 2));
    m_name = "x264";
    m_openedKbps = m_kbps;
    return true;
}

void H264::close()
{
    if (m_ctx) avcodec_free_context(&m_ctx);
    if (m_frame) av_frame_free(&m_frame);
    if (m_chipFrame) av_frame_free(&m_chipFrame);
    if (m_packet) av_packet_free(&m_packet);
    if (m_frames) av_buffer_unref(&m_frames);
    if (m_sws) {
        sws_freeContext(m_sws);
        m_sws = nullptr;
    }
    m_swsFormat = 0;
    m_name = "";
}

bool H264::setRate(int kbps, int64_t nowMs)
{
    kbps = std::clamp(kbps, 150, 40000);
    m_kbps = kbps;
    if (!m_ctx) return false;
    if (!m_frames) {
        // x264 (through libavcodec) takes the new VBV at the next frame
        rateInto(m_ctx);
        return false;
    }
    // The chip's (VA-API takes a speed only with a key frame): made again when
    // it's far off, at most every three seconds. Meanwhile the line's credit
    // keeps the frames within the speed (a little fewer of them when the
    // encoder aims higher), and the key frame carries only what changed
    // (Stream: the sharp tiles stay)
    const double off = double(kbps) / double(std::max(m_openedKbps, 1));
    if ((off > 1.5 || off < 0.7) && nowMs - m_reopenedMs >= 3000) {
        m_reopenedMs = nowMs;
        const int w = m_sourceWidth, h = m_sourceHeight, fps = m_fps;
        const bool ok = open(w, h, fps, kbps);
        return ok;
    }
    return false;
}

bool H264::convert(const uint8_t *data, int stride, uint32_t format)
{
    if (av_frame_make_writable(m_frame) < 0) return false;
    // (even sizes: 4:2:0 shares each colour among four pixels)
    const int w = m_sourceWidth & ~1, h = m_sourceHeight & ~1;
    if (!m_sws || m_swsFormat != format) {
        if (m_sws) sws_freeContext(m_sws);
        const AVPixelFormat src = format == kRGBX ? AV_PIX_FMT_RGB0 : AV_PIX_FMT_BGR0;
        m_sws = sws_getContext(w, h, src, w, h, AVPixelFormat(m_frame->format), SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
        if (!m_sws) return false;
        // BT.709, video range, as the stream says it is
        const int *coefs = sws_getCoefficients(SWS_CS_ITU709);
        sws_setColorspaceDetails(m_sws, coefs, 1, coefs, 0, 0, 1 << 16, 1 << 16);
        m_swsFormat = format;
    }
    const uint8_t *src[1] = {data};
    const int srcStride[1] = {stride};
    return sws_scale(m_sws, src, srcStride, 0, h, m_frame->data, m_frame->linesize) == h;
}

bool H264::encode(const uint8_t *data, int stride, uint32_t format, bool key, std::vector<uint8_t> &out)
{
    out.clear();
    if (!m_ctx || !convert(data, stride, format)) return false;
    AVFrame *input = m_frame;
    if (m_frames) {
        av_frame_unref(m_chipFrame);
        if (av_hwframe_get_buffer(m_frames, m_chipFrame, 0) < 0 || av_hwframe_transfer_data(m_chipFrame, m_frame, 0) < 0) return false;
        input = m_chipFrame;
    }
    input->pts = m_pts++;
    input->pict_type = key ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
    if (key) input->flags |= AV_FRAME_FLAG_KEY;
    else input->flags &= ~AV_FRAME_FLAG_KEY;
    if (avcodec_send_frame(m_ctx, input) < 0) return false;
    for (;;) {
        const int rc = avcodec_receive_packet(m_ctx, m_packet);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) break;
        if (rc < 0) return false;
        out.insert(out.end(), m_packet->data, m_packet->data + m_packet->size);
        av_packet_unref(m_packet);
    }
    return !out.empty();
}
}
