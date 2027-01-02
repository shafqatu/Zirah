#include "encoder.h"
#include "screen.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/dict.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace zrd
{
namespace
{
int align16(int v) { return (v + 15) & ~15; }

// The chip's H.264 maker at this size and speed, opened (nullptr: not here, or
// not so). `lowPower`: Intel's other one (VDEnc), the only one the free driver
// has from Ice Lake on
AVCodecContext *chipEncoder(AVBufferRef *device, AVBufferRef **frames, int width, int height, int fps, int level, int64_t rate,
                            int bufferBits, bool lowPower)
{
    const AVCodec *codec = avcodec_find_encoder_by_name("h264_vaapi");
    if (!codec) return nullptr;
    *frames = av_hwframe_ctx_alloc(device);
    if (!*frames) return nullptr;
    auto *fc = reinterpret_cast<AVHWFramesContext *>((*frames)->data);
    fc->format = AV_PIX_FMT_VAAPI;
    fc->sw_format = AV_PIX_FMT_NV12;
    fc->width = width;
    fc->height = height;
    fc->initial_pool_size = 4;
    if (av_hwframe_ctx_init(*frames) < 0) {
        av_buffer_unref(frames);
        return nullptr;
    }
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    ctx->width = width;
    ctx->height = height;
    ctx->time_base = AVRational{1, 1000};
    ctx->framerate = AVRational{fps, 1};
    ctx->pix_fmt = AV_PIX_FMT_VAAPI;
    ctx->hw_frames_ctx = av_buffer_ref(*frames);
    ctx->profile = AV_PROFILE_H264_MAIN;
    ctx->level = level;
    ctx->max_b_frames = 0;
    ctx->gop_size = 1 << 20;   // a key frame when one is asked for
    ctx->colorspace = AVCOL_SPC_BT709;
    ctx->color_primaries = AVCOL_PRI_BT709;
    ctx->color_trc = AVCOL_TRC_BT709;
    ctx->color_range = AVCOL_RANGE_MPEG;
    ctx->rc_max_rate = rate;
    ctx->rc_buffer_size = bufferBits;
    ctx->bit_rate = rate * 3 / 4;
    ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    av_opt_set(ctx->priv_data, "rc_mode", "VBR", 0);
    av_opt_set_int(ctx->priv_data, "async_depth", 1, 0);   // each frame out before the next goes in
    av_opt_set_int(ctx->priv_data, "sei", 0, 0);
    av_opt_set_int(ctx->priv_data, "aud", 0, 0);
    av_opt_set_int(ctx->priv_data, "low_power", lowPower ? 1 : 0, 0);
    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        av_buffer_unref(frames);
        return nullptr;
    }
    return ctx;
}

// NVIDIA's H.264 maker at this size and speed, on the card's CUDA context,
// fed the pictures in NV12 as the chip's are (the same colours), opened
// (nullptr: not so). Its fastest low-delay settings: no B-frames, no frames
// held back, each key frame asked for an IDR with its SPS and PPS
AVCodecContext *nvidiaEncoder(AVBufferRef *cuda, int width, int height, int fps, int level, int64_t rate, int bufferBits)
{
    const AVCodec *codec = avcodec_find_encoder_by_name("h264_nvenc");
    if (!codec) return nullptr;
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    if (!ctx) return nullptr;
    ctx->width = width;
    ctx->height = height;
    ctx->time_base = AVRational{1, 1000};
    ctx->framerate = AVRational{fps, 1};
    ctx->pix_fmt = AV_PIX_FMT_NV12;
    ctx->hw_device_ctx = av_buffer_ref(cuda);
    ctx->max_b_frames = 0;
    ctx->gop_size = 1 << 30;   // a key frame when one is asked for
    ctx->colorspace = AVCOL_SPC_BT709;
    ctx->color_primaries = AVCOL_PRI_BT709;
    ctx->color_trc = AVCOL_TRC_BT709;
    ctx->color_range = AVCOL_RANGE_MPEG;
    ctx->rc_max_rate = rate;
    ctx->rc_buffer_size = bufferBits;
    ctx->bit_rate = rate * 3 / 4;
    ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    av_opt_set(ctx->priv_data, "preset", "p4", 0);
    av_opt_set(ctx->priv_data, "tune", "ull", 0);
    av_opt_set(ctx->priv_data, "rc", "vbr", 0);
    av_opt_set(ctx->priv_data, "profile", "main", 0);
    av_opt_set(ctx->priv_data, "level", level <= 42 ? "4.2" : level <= 51 ? "5.1" : "5.2", 0);
    av_opt_set_int(ctx->priv_data, "zerolatency", 1, 0);
    av_opt_set_int(ctx->priv_data, "delay", 0, 0);   // each frame out before the next goes in
    av_opt_set_int(ctx->priv_data, "forced-idr", 1, 0);
    av_opt_set_int(ctx->priv_data, "aud", 0, 0);
    if (avcodec_open2(ctx, codec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        return nullptr;
    }
    return ctx;
}

// The first NVIDIA card's name, as its driver gives it ("NVIDIA GeForce GTX 1660 Ti")
std::string nvidiaModel()
{
    DIR *d = opendir("/proc/driver/nvidia/gpus");
    if (!d) return "NVIDIA's card";
    std::string model;
    while (const dirent *e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        FILE *f = fopen((std::string("/proc/driver/nvidia/gpus/") + e->d_name + "/information").c_str(), "re");
        if (!f) continue;
        char line[256];
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, "Model:", 6) != 0) continue;
            const char *v = line + 6;
            while (*v == ' ' || *v == '\t') ++v;
            model.assign(v, strcspn(v, "\n"));
            break;
        }
        fclose(f);
        if (!model.empty()) break;
    }
    closedir(d);
    return model.empty() ? "NVIDIA's card" : model;
}
}

H264::H264() = default;

H264::~H264()
{
    close();
    if (m_device) av_buffer_unref(&m_device);
    if (m_cuda) av_buffer_unref(&m_cuda);
}

bool H264::openNvidiaCard()
{
    // (1 Jan 2027: any program may use NVIDIA's card, the person's choice of 31
    // Dec 2026; Zirah Remote's pictures are made there first, the Acer's x264
    // having made a few a second.) Only with the device files the NVIDIA add-on
    // makes at start-up: the control file, a card, CUDA's memory file. Without
    // them NVIDIA's library would start nvidia-modprobe to make them, which
    // these walls refuse (src/common/nvidiaout.h)
    if (access("/dev/nvidiactl", F_OK) != 0) {
        m_nvidiaName = "none (no NVIDIA driver here)";
        return false;
    }
    // Why not, in --encoders and once a session in the journal
    auto notUsed = [this](const std::string &why) {
        m_nvidiaName = "none (" + why + ")";
        fprintf(stderr, "zirah-remote-desktop: NVIDIA's card isn't used: %s\n", why.c_str());
        return false;
    };
    bool card = false;
    for (int n = 0; n < 16 && !card; ++n) card = access(("/dev/nvidia" + std::to_string(n)).c_str(), R_OK | W_OK) == 0;
    if (!card || access("/dev/nvidiactl", R_OK | W_OK) != 0 || access("/dev/nvidia-uvm", R_OK | W_OK) != 0)
        return notUsed("its device files aren't all there: /dev/nvidiactl, /dev/nvidia0, /dev/nvidia-uvm");
    if (!avcodec_find_encoder_by_name("h264_nvenc")) return notUsed("this FFmpeg has no NVENC");
    // NVIDIA's libraries stay loaded: FFmpeg loads them again for each encoder
    // it opens, and once the walls are sealed nothing new may be mapped to run
    static void *const cuda = dlopen("libcuda.so.1", RTLD_NOW | RTLD_NODELETE);
    static void *const encode = dlopen("libnvidia-encode.so.1", RTLD_NOW | RTLD_NODELETE);
    if (!cuda || !encode) return notUsed(std::string(cuda ? "libnvidia-encode.so.1" : "libcuda.so.1") + " isn't there");
    AVBufferRef *dev = nullptr;
    if (av_hwdevice_ctx_create(&dev, AV_HWDEVICE_TYPE_CUDA, nullptr, nullptr, 0) != 0) return notUsed("CUDA didn't start on it");
    AVCodecContext *ctx = nvidiaEncoder(dev, 640, 480, 30, 42, 2'000'000, 133'000);
    if (!ctx) {
        av_buffer_unref(&dev);
        return notUsed("its H.264 encoder didn't open");
    }
    avcodec_free_context(&ctx);
    m_cuda = dev;
    m_nvidiaName = nvidiaModel() + " (NVENC)";
    return true;
}

bool H264::openChip()
{
    if (m_device || m_cuda) return true;
    openNvidiaCard();
    // A chip whose driver makes H.264 frames, not only one that shows them (1 Jan
    // 2027: an Acer's Intel UHD 630 was taken, its free driver had no encoder of
    // the kind asked for, and every session went to x264 on the processor at a
    // few frames a second): in each, the driver's encoder, then Intel's low-power
    // one (Ice Lake on, with the free driver), then the older Intel driver
    // (Broadwell to Comet Lake, whose encoder is free). Also where NVIDIA's card
    // makes them: a screen opened once the walls are sealed may not get NVIDIA's
    // encoder again, and then the chip's makes its pictures, not the processor
    std::string tried;
    for (int n = 128; n < 136 && !m_device; ++n) {
        const std::string node = "/dev/dri/renderD" + std::to_string(n);
        if (access(node.c_str(), R_OK | W_OK) != 0) continue;
        for (const char *driver : {static_cast<const char *>(nullptr), "i965"}) {
            AVDictionary *opts = nullptr;
            if (driver) av_dict_set(&opts, "driver", driver, 0);
            AVBufferRef *dev = nullptr;
            const int rc = av_hwdevice_ctx_create(&dev, AV_HWDEVICE_TYPE_VAAPI, node.c_str(), opts, 0);
            av_dict_free(&opts);
            if (rc != 0) continue;
            for (const bool lowPower : {false, true}) {
                AVBufferRef *frames = nullptr;
                AVCodecContext *ctx = chipEncoder(dev, &frames, 640, 480, 30, 30, 2'000'000, 133'000, lowPower);
                if (!ctx) continue;
                avcodec_free_context(&ctx);
                av_buffer_unref(&frames);
                m_device = dev;
                m_lowPower = lowPower;
                m_chipName = node + (driver ? std::string(" (") + driver + ")" : std::string()) + (lowPower ? " low power" : "");
                break;
            }
            if (m_device) break;
            av_buffer_unref(&dev);
            tried += (tried.empty() ? "" : ", ") + node.substr(5) + (driver ? std::string(" ") + driver : std::string());
        }
    }
    // (once a session, in the journal: why the processor makes the pictures)
    if (!m_device && !m_cuda && !tried.empty())
        fprintf(stderr, "zirah-remote-desktop: no graphics chip makes H.264 here (%s tried): x264 on the processor\n", tried.c_str());
    return hasChip();
}

bool H264::shareChip(const H264 &other)
{
    if (!m_device && other.m_device) {
        m_device = av_buffer_ref(other.m_device);
        m_chipName = other.m_chipName;
        m_lowPower = other.m_lowPower;
    }
    if (!m_cuda && other.m_cuda) {
        m_cuda = av_buffer_ref(other.m_cuda);
        m_nvidiaName = other.m_nvidiaName;
    }
    // (what failed for the other fails here too: the same card, the same walls)
    m_nvencFails = std::max(m_nvencFails, other.m_nvencFails);
    m_vaapiFails = std::max(m_vaapiFails, other.m_vaapiFails);
    return hasChip();
}

int H264::level() const
{
    // H.264's levels by the pictures a second they carry (Table A-1)
    // (in whole 16-pixel blocks, as the encoder codes them)
    const int bw = align16(m_width), bh = align16(m_height);
    const double mbs = double(bw / 16) * double(bh / 16) * m_fps;
    if (mbs <= 245760 && bw * bh <= 8192 * 256) return 42;   // 1080p60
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
    // The encoder at the screen's own size (even: 4:2:0 shares each colour among
    // four pixels): it fills the last 16-pixel blocks itself and the stream says
    // where the picture ends (its crop). Until 1 Jan 2027 it was opened at the
    // size rounded up to whole blocks, 1080 rows coded as 1088 with nothing to
    // say the last 8 were padding; the app squeezed all 1088 into 1080, so the
    // video sat up to 8 rows higher than the exact tiles beside it (a caret
    // blinking next to sharp text: half a line off, then right again)
    m_width = std::max(2, width & ~1);
    m_height = std::max(2, height & ~1);
    m_fps = std::clamp(fps, 5, 60);
    m_kbps = std::clamp(kbps, 150, 40000);
    m_pts = 0;
    m_packet = av_packet_alloc();
    const char *only = getenv("ZIRAH_RD_ENCODER");   // tests: "nvenc", "vaapi" or "x264"
    auto may = [only](const char *name) { return !only || strcmp(only, name) == 0; };
    // (what one that didn't open left, before the next is tried)
    auto clear = [this] {
        if (m_ctx) avcodec_free_context(&m_ctx);
        if (m_frame) av_frame_free(&m_frame);
        if (m_chipFrame) av_frame_free(&m_chipFrame);
        if (m_frames) av_buffer_unref(&m_frames);
        m_nvenc = false;
    };
    if (m_cuda && may("nvenc") && m_nvencFails < 2) {
        if (openNvidia()) return true;
        ++m_nvencFails;
        clear();
    }
    if (m_device && may("vaapi") && m_vaapiFails < 2) {
        if (openHardware()) return true;
        ++m_vaapiFails;
        clear();
    }
    // (x264 on the processor at 30 pictures a second at most: a screen opened at
    // 60 for the chip's, which failed, would otherwise take the processor)
    m_fps = std::min(m_fps, 30);
    if (may("x264") && openSoftware()) return true;
    close();
    return false;
}

bool H264::fallBack()
{
    if (m_nvenc) m_nvencFails = 2;
    else if (m_frames) m_vaapiFails = 2;
    const int w = m_sourceWidth, h = m_sourceHeight, fps = m_fps, kbps = m_kbps;
    return open(w, h, fps, kbps);
}

bool H264::openNvidia()
{
    const int64_t rate = int64_t(m_kbps) * 1000;
    // (two frames' worth, as rateInto)
    const int buffer = int(std::max<int64_t>(rate * 2 / std::max(m_fps, 1), 64000));
    m_ctx = nvidiaEncoder(m_cuda, m_width, m_height, m_fps, level(), rate, buffer);
    if (!m_ctx) return false;
    m_frame = av_frame_alloc();
    m_frame->format = AV_PIX_FMT_NV12;
    m_frame->width = m_width;
    m_frame->height = m_height;
    if (av_frame_get_buffer(m_frame, 64) < 0) return false;
    // The edges past the screen's own size: black
    memset(m_frame->data[0], 16, size_t(m_frame->linesize[0]) * size_t(m_height));
    memset(m_frame->data[1], 128, size_t(m_frame->linesize[1]) * size_t(m_height / 2));
    m_name = "nvenc";
    m_nvenc = true;
    m_openedKbps = m_kbps;
    return true;
}

bool H264::openHardware()
{
    const int64_t rate = int64_t(m_kbps) * 1000;
    // (two frames' worth, as rateInto)
    const int buffer = int(std::max<int64_t>(rate * 2 / std::max(m_fps, 1), 64000));
    m_ctx = chipEncoder(m_device, &m_frames, m_width, m_height, m_fps, level(), rate, buffer, m_lowPower);
    if (!m_ctx) return false;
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
    m_nvenc = false;
}

bool H264::setRate(int kbps, int64_t nowMs)
{
    m_kbps = std::clamp(kbps, 150, 40000);
    return catchUp(nowMs);
}

bool H264::catchUp(int64_t nowMs)
{
    if (!m_ctx) return false;
    const int kbps = m_kbps;
    if (!m_frames && !m_nvenc) {
        // x264 (through libavcodec) takes the new VBV at the next frame
        if (kbps != m_openedKbps) {
            rateInto(m_ctx);
            m_openedKbps = kbps;
        }
        return false;
    }
    // NVIDIA's and the chip's take a speed only with a key frame (FFmpeg's NVENC
    // makes its next one an IDR when the speed changes; VA-API's encoder is
    // made again): so only when it's far off, NVIDIA's at most every one and a
    // half seconds (in place), the chip's every three (made again). Meanwhile
    // the line's credit keeps the frames within the speed (a little fewer of
    // them when the encoder aims higher), and the key frame carries only what
    // changed (Stream: the sharp tiles stay). Going up, the line's share waits
    // for it at twice its speed (behind(): the screen says it wants more only
    // of a speed the encoder has), so each turn takes it up to twice as fast
    const double off = double(kbps) / double(std::max(m_openedKbps, 1));
    if ((off > 1.5 || off < 0.7) && nowMs - m_reopenedMs >= (m_nvenc ? 1500 : 3000)) {
        m_reopenedMs = nowMs;
        if (m_nvenc) {
            // In the same session (no new one once the walls are sealed), from the next frame
            m_ctx->bit_rate = int64_t(kbps) * 1000 * 3 / 4;
            rateInto(m_ctx);
            m_openedKbps = kbps;
            return true;
        }
        const int w = m_sourceWidth, h = m_sourceHeight, fps = m_fps;
        const bool ok = open(w, h, fps, kbps);
        return ok;
    }
    return false;
}

double H264::frameBytes() const
{
    const double kbps = (m_frames || m_nvenc) ? 0.75 * m_openedKbps : double(m_kbps);
    return kbps * 1000.0 / 8.0 / double(std::max(m_fps, 1));
}

bool H264::behind() const
{
    return (m_frames || m_nvenc) && m_kbps >= 2 * std::max(m_openedKbps, 1);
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
    m_broken = false;
    if (!m_ctx) return false;
    if (!convert(data, stride, format)) {
        m_broken = true;
        return false;
    }
    AVFrame *input = m_frame;
    if (m_frames) {
        av_frame_unref(m_chipFrame);
        if (av_hwframe_get_buffer(m_frames, m_chipFrame, 0) < 0 || av_hwframe_transfer_data(m_chipFrame, m_frame, 0) < 0) {
            m_broken = true;
            return false;
        }
        input = m_chipFrame;
    }
    input->pts = m_pts++;
    input->pict_type = key ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
    if (key) input->flags |= AV_FRAME_FLAG_KEY;
    else input->flags &= ~AV_FRAME_FLAG_KEY;
    if (avcodec_send_frame(m_ctx, input) < 0) {
        m_broken = true;
        return false;
    }
    for (;;) {
        const int rc = avcodec_receive_packet(m_ctx, m_packet);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) break;
        if (rc < 0) {
            m_broken = true;
            return false;
        }
        out.insert(out.end(), m_packet->data, m_packet->data + m_packet->size);
        av_packet_unref(m_packet);
    }
    return !out.empty();
}
}
