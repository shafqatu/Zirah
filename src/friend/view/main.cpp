// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-friend-view: unpacks a friend's pictures (VP8, from another computer)
// where a booby-trapped one can do nothing: behind zirah-seal's walls (spec
// "friend-view"), without a network, files, a screen or buses.
//
//   in:   length (u32, little-endian), a VP8 picture
//   out:  width, height (u32 each), the picture as BGRA rows; 0, 0 when it
//         couldn't be unpacked
#include "seal.h"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

#include <vpx/vp8dx.h>
#include <vpx/vpx_decoder.h>

namespace
{
constexpr uint32_t kMaxIn = 4u << 20, kMaxSide = 8192, kMaxPixels = 16u << 20;

bool readAll(void *to, size_t n)
{
    auto *p = static_cast<uint8_t *>(to);
    while (n) {
        const ssize_t r = ::read(0, p, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        p += r;
        n -= size_t(r);
    }
    return true;
}

bool writeAll(const void *from, size_t n)
{
    const auto *p = static_cast<const uint8_t *>(from);
    while (n) {
        const ssize_t r = ::write(1, p, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        p += r;
        n -= size_t(r);
    }
    return true;
}

inline uint8_t clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : uint8_t(v); }

// BT.601, limited range, as VP8 has it
void toBgra(const vpx_image_t *i, std::vector<uint8_t> &out)
{
    const unsigned w = i->d_w, h = i->d_h;
    out.resize(8 + size_t(w) * h * 4);
    uint8_t *o = out.data();
    const uint32_t head[2] = {w, h};
    std::memcpy(o, head, 8);
    o += 8;
    for (unsigned y = 0; y < h; ++y) {
        const uint8_t *Y = i->planes[VPX_PLANE_Y] + size_t(i->stride[VPX_PLANE_Y]) * y;
        const uint8_t *U = i->planes[VPX_PLANE_U] + size_t(i->stride[VPX_PLANE_U]) * (y / 2);
        const uint8_t *V = i->planes[VPX_PLANE_V] + size_t(i->stride[VPX_PLANE_V]) * (y / 2);
        for (unsigned x = 0; x < w; ++x, o += 4) {
            const int c = 298 * (Y[x] - 16), d = U[x / 2] - 128, e = V[x / 2] - 128;
            o[0] = clip((c + 516 * d + 128) >> 8);
            o[1] = clip((c - 100 * d - 208 * e + 128) >> 8);
            o[2] = clip((c + 409 * e + 128) >> 8);
            o[3] = 255;
        }
    }
}
}

int main(int argc, char **argv)
{
    zirah::seal("friend-view", argc, argv);
    ::fcntl(1, F_SETPIPE_SZ, 1 << 20);   // fewer turns for a big picture
    vpx_codec_ctx_t codec;
    if (vpx_codec_dec_init(&codec, vpx_codec_vp8_dx(), nullptr, 0) != VPX_CODEC_OK) return 1;
    std::vector<uint8_t> in, out;
    const uint8_t none[8] = {};
    bool whole = false;   // a whole picture has come: the changes after it make sense
    for (uint32_t n; readAll(&n, 4);) {
        if (n == 0 || n > kMaxIn) return 2;
        in.resize(n);
        if (!readAll(in.data(), n)) break;
        vpx_codec_stream_info_t info{};
        info.sz = sizeof info;
        const bool key = vpx_codec_peek_stream_info(vpx_codec_vp8_dx(), in.data(), n, &info) == VPX_CODEC_OK && info.is_kf;
        if (key && (info.w == 0 || info.h == 0 || info.w > kMaxSide || info.h > kMaxSide || uint64_t(info.w) * info.h > kMaxPixels)) return 3;
        bool ok = (whole || key) && vpx_codec_decode(&codec, in.data(), n, nullptr, 0) == VPX_CODEC_OK;
        vpx_codec_iter_t it = nullptr;
        const vpx_image_t *image = ok ? vpx_codec_get_frame(&codec, &it) : nullptr;
        ok = image && image->fmt == VPX_IMG_FMT_I420 && image->d_w && image->d_h && image->d_w <= kMaxSide && image->d_h <= kMaxSide;
        if (ok) {
            whole = true;
            toBgra(image, out);
        } else whole = whole && !key;
        if (!(ok ? writeAll(out.data(), out.size()) : writeAll(none, 8))) return 0;
    }
    return 0;
}
