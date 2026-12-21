// SPDX-License-Identifier: GPL-3.0-or-later
#include "vectors.h"
#include "middles.h"

#include <cmath>

namespace zirah::meaning
{
namespace
{
// Each number is about 1/16 on average; past ±0.35 is so rare that the edge is enough
constexpr float kScale = 360.0f;
}

bool unit(Vec *v)
{
    double s = 0;
    for (float x : *v) s += double(x) * double(x);
    s = std::sqrt(s);
    if (!(s > 1e-6) || !std::isfinite(s)) return false;
    for (float &x : *v) x = float(double(x) / s);
    return true;
}

bool settle(const float *raw, qsizetype count, Side side, Vec *out)
{
    if (!raw || count < kNumbers) return false;
    for (int i = 0; i < kNumbers; ++i) (*out)[size_t(i)] = raw[i];
    if (!unit(out)) return false;
    const float *middle = side == Side::Question ? kQuestionMiddle : side == Side::Paper ? kPaperMiddle : kPictureMiddle;
    for (int i = 0; i < kNumbers; ++i) (*out)[size_t(i)] -= middle[i];
    return unit(out);
}

QByteArray pack(const Vec &v)
{
    QByteArray b(kNumbers, Qt::Uninitialized);
    for (int i = 0; i < kNumbers; ++i) b[i] = char(qint8(qBound(-127, int(std::lround(v[size_t(i)] * kScale)), 127)));
    return b;
}

Vec unpack(const char *bytes)
{
    Vec v;
    for (int i = 0; i < kNumbers; ++i) v[size_t(i)] = float(qint8(bytes[i])) / kScale;
    unit(&v);
    return v;
}

float closeness(const Vec &a, const Vec &b)
{
    float s = 0;
    for (int i = 0; i < kNumbers; ++i) s += a[size_t(i)] * b[size_t(i)];
    return s;
}

float closeness(const Vec &a, const char *packed)
{
    float s = 0;
    closeness(a, packed, 1, &s);
    return s;
}

void closeness(const Vec &a, const char *packed, qsizetype count, float *out)
{
    // Whole numbers, which every processor adds many at a time
    qint16 q[kNumbers];
    for (int i = 0; i < kNumbers; ++i) q[i] = qint16(qBound(-32000, int(std::lround(a[size_t(i)] * 8192.0f)), 32000));
    const auto *b = reinterpret_cast<const qint8 *>(packed);
    for (qsizetype n = 0; n < count; ++n, b += kNumbers) {
        qint32 s = 0;
        for (int i = 0; i < kNumbers; ++i) s += qint32(q[i]) * qint32(b[i]);
        out[n] = float(s) / (8192.0f * kScale);
    }
}
}
