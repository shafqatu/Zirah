#pragma once
// For the wire fuzz targets (src/fuzz/wire): the bytes a local app sends reach
// a service's takeFrames() as its socket's readyRead hands them over, all at
// once or in pieces of any size. Both ways must give the same requests and the
// same verdict (close or not); a difference is a fault and stops the run.
#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace fuzzwire
{
struct Outcome
{
    QList<QJsonObject> frames;
    bool ok = true;     // false: the service closes the connection
};

inline uint64_t hashOf(const uint8_t *d, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 1099511628211ull;
    return h;
}

// `take(buffer, onFrame)` calls the service's own takeFrames; `guard`: the
// service's check before it (a buffer bigger than one frame can be: close), 0 none
template <typename Take> Outcome stream(const uint8_t *data, size_t size, bool pieces, qsizetype guard, Take take)
{
    Outcome out;
    QByteArray buffer;
    uint64_t rng = hashOf(data, size) | 1;
    size_t at = 0;
    while (at < size) {
        size_t n = size - at;
        if (pieces) {
            rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
            // often a few bytes (a length cut in two), else a socket's usual pieces
            const size_t pick = (rng >> 8) % 4 == 0 ? 1 + (rng >> 16) % 5 : 1 + (rng >> 16) % 300;
            n = std::min(n, pick);
        }
        buffer.append(reinterpret_cast<const char *>(data + at), qsizetype(n));
        at += n;
        if (guard > 0 && buffer.size() > guard) {
            out.ok = false;
            return out;
        }
        if (!take(buffer, [&out](const QJsonObject &o) { out.frames << o; })) {
            out.ok = false;
            return out;
        }
    }
    return out;
}

inline void sameEitherWay(const Outcome &whole, const Outcome &pieces)
{
    if (whole.ok != pieces.ok || whole.frames != pieces.frames) {
        std::fprintf(stderr, "==fuzzwire== cut into pieces the stream gave %d frames (ok %d), whole %d frames (ok %d)\n",
                     int(pieces.frames.size()), int(pieces.ok), int(whole.frames.size()), int(whole.ok));
        std::abort();
    }
}

// The reply a service writes (the answer with the request's "id", whatever JSON
// that was) must come back whole through the client's own takeFrames
template <typename Frame, typename Take> void replyComesBack(const QJsonObject &answer, Frame frame, Take take)
{
    QByteArray bytes = frame(answer);
    QList<QJsonObject> got;
    const bool ok = take(bytes, [&got](const QJsonObject &o) { got << o; });
    if (!ok || got.size() != 1 || !bytes.isEmpty() || got.first().value(QLatin1String("id")) != answer.value(QLatin1String("id"))) {
        std::fprintf(stderr, "==fuzzwire== a reply didn't come back whole (ok %d, %d frames, %d bytes left)\n", int(ok), int(got.size()),
                     int(bytes.size()));
        std::abort();
    }
}

// The services' numbers from requests: qint64(value.toDouble()). Out of range that
// cast is undefined in C++; arm64 (and most of x86-64's cases) saturate, as here,
// so the code under test sees what it would see in the service
inline qint64 number(const QJsonValue &v)
{
    const double d = v.toDouble();
    if (!(d == d)) return 0;
    if (d >= 9223372036854775807.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return qint64(d);
}
}   // namespace fuzzwire
