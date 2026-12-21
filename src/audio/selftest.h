#pragma once
#include <QString>

namespace Audio
{
// Checks of Zirah Audio without a screen, in a home folder of its own
// inside `folder` (nothing of the person's is read or changed): sample
// files made with ffmpeg in every format (MP3, AAC and ALAC in M4A, FLAC,
// WAV, AIFF, Ogg Vorbis, Opus, WMA, WavPack) plus hand-made APE, DSF and
// DFF, then tags written and read in each, the library scan (sealed
// scanner, cover art, recordings, hidden files), FTS search, editing many
// songs at once, the scanner's walls (--check-sandbox), lyrics and their
// timing, playlists, every format playing, gapless order, the queue's
// commands and its keeping between runs, ReplayGain measured and written,
// the equalizer's filter, speed, outputs, the sleep timer, files from
// elsewhere, MPRIS's metadata, Cast's device list and the folder watch.
// Prints each check and a count; returns 0 when everything passed.
int runSelfTest(const QString &folder);
}
