#pragma once
// zirah-audio-scan --loudness: how loud each song is, measured the EBU R128
// way (libebur128) over the whole song, decoded with FFmpeg's libraries; and
// each album's loudness over all its songs together. The gains are
// ReplayGain 2.0's: what brings the song (or album) to -18 LUFS.
//
// One JSON line per song, then one per album:
//   {"path", "ok": true, "loudness": LUFS, "gain": dB, "peak": 0..1 (sample peak)}
//   {"path", "ok": false, "error": "…"}            (a silent song is left out of its album)
//   {"album": true, "paths": [...], "ok", "loudness", "gain", "peak"}
#include <QJsonObject>
#include <QStringList>

#include <ebur128.h>

namespace scan
{
class AlbumLoudness
{
  public:
    ~AlbumLoudness();
    /** Measures one song; its measure is kept for the album. */
    QJsonObject add(const QString &path);
    /** The album's line, and a fresh start for the next album. */
    QJsonObject finish();

  private:
    QList<ebur128_state *> m_states;
    QStringList m_paths;
    double m_peak = 0;
};
}
