// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The screen or a window as VP8, for a friend who helps (../CONTRACT.md): what
// zirah-cast-mirror does with --format vp8. Built into that program, the only
// one the capture plugin gives a stream of the screen to for the desktop.
//
// On standard output, for each picture: its length and its time (u32 each,
// little-endian; milliseconds), then the picture. On standard input, lines:
// "key" (a whole picture, please) and "rate N" (kbit/s); its end ends this.
#include <QImage>

#include <atomic>
#include <functional>

namespace friendmirror
{
/** next(): the picture now, or a null one when the screen or window is gone. */
int stream(const std::function<QImage()> &next, int fps, std::atomic<bool> &stop, std::atomic<bool> &paused);
}
