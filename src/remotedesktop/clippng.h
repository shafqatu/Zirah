#pragma once
// A picture the app copied, made again here before the Zirah's clipboard has
// it (src/remote/CONTRACT.md "Clipboard pictures and dropped files"): read
// (libpng) behind this program's walls and written anew from its pixels
// alone, so what an app here pastes is a PNG this Zirah made, never the other
// computer's bytes (no text, colour profile or other chunk of theirs, nothing
// a picture reader might trip on).
#include <cstddef>
#include <cstdint>
#include <vector>

namespace zrd
{
constexpr uint32_t kClipSide = 16384;              // each side at most (the line's and the shell's)
constexpr uint64_t kClipPixels = uint64_t(64) << 20;
constexpr size_t kClipBytes = size_t(16) << 20;    // the copy, as it came and as it goes

// @in, a PNG, read and written again (8-bit RGB, or RGBA when it has see-through
// parts): false when it isn't one, it's bigger than a copy may be, or the new
// one would be
bool cleanPng(const uint8_t *in, size_t len, std::vector<uint8_t> &out);
}
