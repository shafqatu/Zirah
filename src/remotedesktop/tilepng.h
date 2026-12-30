#pragma once
// A part of the screen exactly, as PNG (the exact tiles: src/remote/CONTRACT.md)
#include "screen.h"

#include <cstdint>
#include <vector>

namespace zrd
{
// From a BGRX or RGBX picture; false: couldn't
bool png(const Frame &frame, const Rect &r, std::vector<uint8_t> &out);
}
