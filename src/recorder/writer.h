#pragma once
// Writes sound into a file with one of the presets. Takes 48 kHz float
// samples (interleaved) in any amounts.
//
// Opus goes through the libopus API itself, not FFmpeg's wrapper, which can't
// switch DTX on: with DTX a pause costs a byte or two every 20 ms instead of a
// full packet. Its packets go into Ogg with libavformat's muxer (OpusHead as
// the stream's extradata, the encoder's lookahead as pre-skip, times in 48 kHz
// samples; the last packet's shorter duration trims the padding off the end).
// FLAC, AAC and PCM go through libavcodec.
//
// While recording, the file is "NAME.part" in ~/.local/share/zirah/recorder/
// recording (basics.h), in a form that stays playable if the app or the computer stops: Ogg and
// FLAC are streamable as they are (Ogg pages of a quarter second), M4A is
// written as fragmented MP4 (a fragment every half second), WAV is plain.
// The writer pushes what it has to the disk every quarter second, so a crash
// loses well under a second.
#include "basics.h"
#include "presets.h"

#include <QString>
#include <vector>

struct AVFormatContext;
struct AVStream;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct OpusEncoder;

namespace Rec
{
struct WriterOptions
{
    const Preset *preset = nullptr;
    int channels = 1;       // what the samples have (the preset's, or the source's for lossless)
    int bits = 16;          // FLAC and WAV: 16 or 24
    bool part = true;       // the streamable form for recording; false: the final form
    bool dtx = true;        // Opus: off only to measure what DTX saves
    Markers chapters;       // final M4A: written as MP4 chapters (other formats get theirs from Tags)
    double duration = 0;    // final M4A: the length, for the last chapter's end
};

class FileWriter
{
  public:
    FileWriter() = default;
    ~FileWriter();
    FileWriter(const FileWriter &) = delete;
    FileWriter &operator=(const FileWriter &) = delete;

    bool open(const QString &path, const WriterOptions &options);
    // Interleaved samples, options.channels of them a frame
    bool write(const float *samples, qint64 frames);
    // The encoder's last packets, the file's end, closed
    bool finish();
    // For the self-test: the file as a crash would leave it (what reached the
    // disk at the last flush, no ending)
    void abandon();
    // Push what the muxer holds to the disk (done every second by itself)
    void flush();

    QString error() const { return m_error; }
    QString path() const { return m_path; }
    qint64 frames() const { return m_inFrames; }      // samples a channel taken so far
    qint64 bytes() const;                            // the file's size on disk now
    bool isOpen() const { return m_fmt != nullptr; }

    // The muxer FFmpeg uses for a preset's files
    static const char *muxerFor(const Preset &preset, bool part);
    // MP4 chapters for markers. MP4's chapter track always starts at 0, so
    // when the first marker is later a chapter named "Start" goes first
    // (Media::probe leaves it out again)
    static void addMp4Chapters(AVFormatContext *fmt, const Markers &markers, double duration);

  private:
    bool fail(const QString &why);
    bool openOpus();
    bool openLav();
    bool encodeOpusFrame(const float *frame, int duration);
    bool encodeLavFrame(const float *samples, int frames);
    bool drainLav();
    bool writePacket(AVPacket *pkt);
    void close();

    WriterOptions m_o;
    QString m_path, m_error;
    AVFormatContext *m_fmt = nullptr;
    AVStream *m_st = nullptr;
    AVCodecContext *m_enc = nullptr;
    AVFrame *m_frame = nullptr;
    AVPacket *m_pkt = nullptr;
    OpusEncoder *m_opus = nullptr;
    int m_lookahead = 0;           // Opus pre-skip
    int m_frameSize = 960;         // samples a channel each encoder frame
    std::vector<float> m_pending;  // samples waiting for a whole frame
    qint64 m_inFrames = 0;         // taken in
    qint64 m_codedFrames = 0;      // sent to the encoder (Opus: whole frames)
    qint64 m_sinceFlush = 0;
    qint64 m_flushedBytes = 0;     // the file's size at the last flush (what a crash keeps)
    bool m_finished = false;
};
}
