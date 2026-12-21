#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// What search by meaning keeps of a passage or a picture: 256 small numbers
// (one byte each) from EmbeddingGemma 2. Things that mean the same point the
// same way, so closeness is one multiplication and addition a number.
//
// The model gives 768 numbers, the most telling first; the first 256 keep
// nearly all of it. Every question, every paper and every picture also shares
// a lot with every other ("this is a question", "this is Urdu"): that common
// part (middles.h, measured once over made-up texts in several languages) is
// taken away first, which put the right one first noticeably more often in
// Urdu (out of 48: 18 → 24) and a little in English.
#include <QByteArray>
#include <QList>

#include <array>

namespace zirah::meaning
{
constexpr int kNumbers = 256;
using Vec = std::array<float, kNumbers>;
enum class Side { Question, Paper, Picture };

/** The model's numbers (at least 256 of them) → cut, its side's middle taken away, length 1; false when there's nothing to go on */
bool settle(const float *raw, qsizetype count, Side side, Vec *out);
/** Length 1 again (an average of several); false for nothing */
bool unit(Vec *v);
/** One byte a number, for the index */
QByteArray pack(const Vec &v);
Vec unpack(const char *bytes);
/** How close two are: 1 the same, 0 nothing to do with each other */
float closeness(const Vec &a, const Vec &b);
float closeness(const Vec &a, const char *packed);
/** Many packed ones at once (count × 256 bytes) */
void closeness(const Vec &a, const char *packed, qsizetype count, float *out);
}
