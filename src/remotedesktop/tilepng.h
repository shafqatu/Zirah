#pragma once
// A part of the screen exactly, as PNG (the exact tiles: src/remote/CONTRACT.md)
#include "screen.h"

#include <cstdint>
#include <vector>

namespace zrd
{
// From a BGRX or RGBX picture; false: couldn't
bool png(const Frame &frame, const Rect &r, std::vector<uint8_t> &out);
// From width × height RGBA pixels, rows of width * 4 bytes (the pointer's picture)
bool pngRgba(const uint8_t *rgba, int width, int height, std::vector<uint8_t> &out);
}
