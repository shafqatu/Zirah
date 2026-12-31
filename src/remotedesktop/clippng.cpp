#include "clippng.h"

#include <png.h>

#include <cstring>
#include <new>

namespace zrd
{
namespace
{
void put(png_structp png, png_bytep data, size_t n)
{
    auto *out = static_cast<std::vector<uint8_t> *>(png_get_io_ptr(png));
    if (out->size() + n > kClipBytes) png_error(png, "too big");
    try {
        out->insert(out->end(), data, data + n);
    } catch (const std::bad_alloc &) {
        png_error(png, "no memory");
    }
}
void flush(png_structp) {}

// Its pixels (8-bit, row after row) as a new PNG of nothing else
bool write(const uint8_t *pixels, uint32_t width, uint32_t height, bool alpha, std::vector<uint8_t> &out)
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!info) {
        png_destroy_write_struct(&png, nullptr);
        return false;
    }
    const size_t stride = size_t(width) * (alpha ? 4 : 3);
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return false;
    }
    png_set_write_fn(png, &out, put, flush);
    png_set_IHDR(png, info, width, height, 8, alpha ? PNG_COLOR_TYPE_RGB_ALPHA : PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    // (quick, as the app's ⌘V waits for it; libpng picks each row's filter)
    png_set_compression_level(png, 3);
    png_write_info(png, info);
    for (uint32_t y = 0; y < height; ++y) png_write_row(png, const_cast<png_bytep>(pixels + size_t(y) * stride));
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    return true;
}
}

bool cleanPng(const uint8_t *in, size_t len, std::vector<uint8_t> &out)
{
    out.clear();
    if (!in || len < 8 || len > kClipBytes) return false;
    png_image image;
    std::memset(&image, 0, sizeof image);
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, in, len)) return false;
    // Its size from its first chunk: one too big isn't read at all
    if (image.width == 0 || image.height == 0 || image.width > kClipSide || image.height > kClipSide
        || uint64_t(image.width) * image.height > kClipPixels) {
        png_image_free(&image);
        return false;
    }
    const bool alpha = (image.format & PNG_FORMAT_FLAG_ALPHA) != 0;
    image.format = alpha ? PNG_FORMAT_RGBA : PNG_FORMAT_RGB;
    std::vector<uint8_t> pixels;
    try {
        pixels.resize(PNG_IMAGE_SIZE(image));
    } catch (const std::bad_alloc &) {
        png_image_free(&image);
        return false;
    }
    if (!png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr)) {
        png_image_free(&image);
        return false;
    }
    const bool ok = write(pixels.data(), image.width, image.height, alpha, out);
    if (!ok) out.clear();
    return ok;
}
}
