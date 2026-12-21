#include "mkvstream.h"

#include <QtEndian>
#include <cstring>

namespace rec::mkv {
namespace {

// EBML variable-length size: the leading 1 bit marks the length. All-ones
// values are reserved ("unknown"), hence the strict comparison.
QByteArray vint(quint64 n)
{
    for (int len = 1; len <= 8; ++len) {
        if (n < (quint64(1) << (7 * len)) - 1) {
            const quint64 v = (quint64(1) << (7 * len)) | n;
            QByteArray out(len, '\0');
            for (int i = 0; i < len; ++i) out[i] = char((v >> (8 * (len - 1 - i))) & 0xff);
            return out;
        }
    }
    return {};
}

QByteArray id(quint32 v)
{
    QByteArray out;
    for (int shift = 24; shift >= 0; shift -= 8)
        if ((v >> shift) || !out.isEmpty()) out.append(char((v >> shift) & 0xff));
    return out;
}

QByteArray element(quint32 elementId, const QByteArray &payload)
{
    return id(elementId) + vint(quint64(payload.size())) + payload;
}

QByteArray uintElement(quint32 elementId, quint64 v)
{
    QByteArray payload;
    do { payload.prepend(char(v & 0xff)); v >>= 8; } while (v);
    return element(elementId, payload);
}

QByteArray floatElement(quint32 elementId, double v)
{
    QByteArray payload(8, '\0');
    qToBigEndian(v, payload.data());
    return element(elementId, payload);
}

QByteArray stringElement(quint32 elementId, const QString &s)
{
    return element(elementId, s.toUtf8());
}

// Element ids (Matroska specification)
enum : quint32 {
    EBML = 0x1A45DFA3, EBMLVersion = 0x4286, EBMLReadVersion = 0x42F7, EBMLMaxIDLength = 0x42F2,
    EBMLMaxSizeLength = 0x42F3, DocType = 0x4282, DocTypeVersion = 0x4287, DocTypeReadVersion = 0x4285,
    Segment = 0x18538067, Info = 0x1549A966, TimestampScale = 0x2AD7B1, MuxingApp = 0x4D80, WritingApp = 0x5741,
    Tracks = 0x1654AE6B, TrackEntry = 0xAE, TrackNumber = 0xD7, TrackUID = 0x73C5, TrackType = 0x83,
    FlagLacing = 0x9C, CodecID = 0x86, Name = 0x536E, DefaultDuration = 0x23E383,
    Video = 0xE0, PixelWidth = 0xB0, PixelHeight = 0xBA, ColourSpace = 0x2EB524,
    Audio = 0xE1, SamplingFrequency = 0xB5, Channels = 0x9F, BitDepth = 0x6264,
    Cluster = 0x1F43B675, Timestamp = 0xE7, SimpleBlock = 0xA3,
};

}

QByteArray header(int width, int height, int fps, const QList<AudioTrack> &audio)
{
    QByteArray out = element(EBML, uintElement(EBMLVersion, 1) + uintElement(EBMLReadVersion, 1)
                                       + uintElement(EBMLMaxIDLength, 4) + uintElement(EBMLMaxSizeLength, 8)
                                       + stringElement(DocType, QStringLiteral("matroska"))
                                       + uintElement(DocTypeVersion, 4) + uintElement(DocTypeReadVersion, 2));
    // A live stream: the Segment's size is unknown (all ones).
    out += id(Segment) + QByteArray::fromHex("01FFFFFFFFFFFFFF");
    out += element(Info, uintElement(TimestampScale, 1000000)   // 1 ms
                             + stringElement(MuxingApp, QStringLiteral("zirah-screenshot"))
                             + stringElement(WritingApp, QStringLiteral("zirah-screenshot")));

    QByteArray tracks = element(TrackEntry,
        uintElement(TrackNumber, 1) + uintElement(TrackUID, 1) + uintElement(TrackType, 1)
        + uintElement(FlagLacing, 0) + stringElement(CodecID, QStringLiteral("V_UNCOMPRESSED"))
        + uintElement(DefaultDuration, quint64(1000000000.0 / qMax(1, fps)))
        + element(Video, uintElement(PixelWidth, quint64(width)) + uintElement(PixelHeight, quint64(height))
                             + element(ColourSpace, QByteArrayLiteral("BGRA"))));
    int number = 2;
    for (const AudioTrack &a : audio) {
        tracks += element(TrackEntry,
            uintElement(TrackNumber, quint64(number)) + uintElement(TrackUID, quint64(number)) + uintElement(TrackType, 2)
            + uintElement(FlagLacing, 0) + stringElement(CodecID, QStringLiteral("A_PCM/INT/LIT"))
            + stringElement(Name, a.name)
            + element(Audio, floatElement(SamplingFrequency, a.rate) + uintElement(Channels, quint64(a.channels))
                                 + uintElement(BitDepth, 16)));
        ++number;
    }
    out += element(Tracks, tracks);
    return out;
}

QByteArray blockPrefix(int track, qint64 timestampMs, qint64 payloadSize)
{
    // SimpleBlock: track number (vint), 16-bit relative timestamp (0: the
    // cluster's own timestamp is the block's), flags (keyframe).
    QByteArray block = vint(quint64(track));
    block.append('\0').append('\0').append(char(0x80));
    const QByteArray stamp = uintElement(Timestamp, quint64(qMax<qint64>(0, timestampMs)));
    const quint64 blockSize = quint64(block.size()) + quint64(payloadSize);
    const QByteArray simpleHead = id(SimpleBlock) + vint(blockSize);
    const quint64 clusterSize = quint64(stamp.size() + simpleHead.size()) + blockSize;
    return id(Cluster) + vint(clusterSize) + stamp + simpleHead + block;
}

}
