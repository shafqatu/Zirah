#pragma once
// Small things the whole recorder shares: the sample rate, markers, the
// waveform's peaks, where recordings and the index live, and how times and
// sizes are written for people.
#include <QByteArray>
#include <QList>
#include <QString>
#include <QVariantList>

#include <algorithm>
#include <cmath>

namespace Rec
{
// Everything is recorded and edited at 48 kHz (Opus's own rate)
constexpr int kRate = 48000;
// One waveform peak (a min and a max) every 20 ms
constexpr int kPeakFrames = 960;
constexpr double kPeakSeconds = double(kPeakFrames) / kRate;

// A marker: a named moment in a recording ("Marker 1" until renamed).
// Kept as chapters in the file (not in WAV) and in the recorder's index.
struct Marker
{
    QString name;
    double time = 0;   // seconds from the start
};
using Markers = QList<Marker>;

QVariantList markersToVariant(const Markers &markers);   // [{name, time}]
Markers markersFromVariant(const QVariantList &list);
// Sorted by time
void sortMarkers(Markers &markers);
// The next free "Marker N" name
QString nextMarkerName(const Markers &markers);

// Peaks are stored as signed bytes, min then max, on a square-root scale:
// quiet sounds (a room's hiss at −60 dB) still show and can be found, and a
// whole hour is 180,000 pairs (about 360 KB, less once compressed).
inline qint8 peakByte(float v)
{
    const float a = std::min(1.0f, std::abs(v));
    const int q = int(std::lround(std::sqrt(a) * 127.0f));
    return qint8(v < 0 ? -q : q);
}
inline float peakValue(qint8 b)
{
    const float a = std::abs(int(b)) / 127.0f;
    return b < 0 ? -a * a : a * a;
}

// Turns interleaved samples into peak pairs, 20 ms at a time
class PeakMaker
{
  public:
    void add(const float *samples, qint64 frames, int channels, QByteArray &out);
    void flush(QByteArray &out);   // the last, shorter stretch
    void reset() { m_min = 1; m_max = -1; m_count = 0; }

  private:
    float m_min = 1, m_max = -1;
    int m_count = 0;
};

// Folders. ZIRAH_RECORDER_DIR, ZIRAH_RECORDER_DATA and ZIRAH_RECORDER_CACHE
// move them (tests). Zirah's AppArmor profiles don't let apps write hidden
// files in visible folders, so nothing half-made is ever in ~/Music/Recordings:
// the recording in progress and the new versions of edits are made in
// ~/.local/share/zirah/recorder (the same disk as home, so putting them in
// place is a rename).
QString recordingsFolder();                 // ~/Music/Recordings
QString indexFolder();                      // ~/.local/share/zirah/recorder
QString inProgressFolder();                 // ~/.local/share/zirah/recorder/recording (.part files)
QString workFolder();                       // ~/.local/share/zirah/recorder/work (edits being made)
QString cacheFolder();                      // ~/.cache/zirah/recorder (previews)
QString settingsFile();                     // ~/.config/zirah/recorder.json

// "4.05", "1.02.33" (minutes.seconds or hours.minutes.seconds, as Zirah writes times)
QString clockText(double seconds);
// "00:01:02.500", for Vorbis chapter comments
QString chapterTime(double seconds);
// "12.4 MB"
QString sizeText(qint64 bytes);

// Audio files the list shows
bool isRecordingFile(const QString &fileName);
// The file written while recording: "inProgressFolder()/NAME.part" for the
// final "recordingsFolder()/NAME"; it stays playable if the app stops
QString partPathFor(const QString &finalPath);
QString finalPathForPart(const QString &partPath);
bool isPartFile(const QString &fileName);
}
