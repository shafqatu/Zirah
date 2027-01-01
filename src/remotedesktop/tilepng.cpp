#include "tilepng.h"

#include <png.h>

#include <cstring>

namespace zrd
{
bool png(const Frame &frame, const Rect &rect, std::vector<uint8_t> &out)
{
    out.clear();
    const Rect r = rect.clipped(frame.width, frame.height);
    if (r.empty() || !frame.data) return false;
    // Packed RGB (the fourth byte is nothing)
    std::vector<uint8_t> rgb(size_t(r.w) * size_t(r.h) * 3);
    const bool bgr = frame.format == kBGRX;
    for (int y = 0; y < r.h; ++y) {
        const uint8_t *s = frame.data + size_t(r.y + y) * size_t(frame.stride) + size_t(r.x) * 4;
        uint8_t *d = rgb.data() + size_t(y) * size_t(r.w) * 3;
        for (int x = 0; x < r.w; ++x, s += 4, d += 3) {
            d[0] = bgr ? s[2] : s[0];
            d[1] = s[1];
            d[2] = bgr ? s[0] : s[2];
        }
    }
    png_image image;
    std::memset(&image, 0, sizeof image);
    image.version = PNG_IMAGE_VERSION;
    image.width = png_uint_32(r.w);
    image.height = png_uint_32(r.h);
    image.format = PNG_FORMAT_RGB;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&image, nullptr, &size, 0, rgb.data(), r.w * 3, nullptr) || size == 0) return false;
    out.resize(size);
    if (!png_image_write_to_memory(&image, out.data(), &size, 0, rgb.data(), r.w * 3, nullptr)) {
        out.clear();
        return false;
    }
    out.resize(size);
    return true;
}

bool pngRgba(const uint8_t *rgba, int width, int height, std::vector<uint8_t> &out)
{
    out.clear();
    if (!rgba || width <= 0 || height <= 0) return false;
    png_image image;
    std::memset(&image, 0, sizeof image);
    image.version = PNG_IMAGE_VERSION;
    image.width = png_uint_32(width);
    image.height = png_uint_32(height);
    image.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&image, nullptr, &size, 0, rgba, width * 4, nullptr) || size == 0) return false;
    out.resize(size);
    if (!png_image_write_to_memory(&image, out.data(), &size, 0, rgba, width * 4, nullptr)) {
        out.clear();
        return false;
    }
    out.resize(size);
    return true;
}
}
