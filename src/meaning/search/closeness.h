#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// How close is close: measured 18 Dec 2026 on 24 made-up papers in four
// languages and 28 painted pictures (docs/design.md, "Search by meaning").
// A right paper lies around 0.41 from an English question, the closest wrong
// one of 92 around 0.26; a right picture around 0.45, a wrong one around 0.21.
#include <algorithm>

namespace zirah::meaning
{
struct Scale
{
    float some, good, very;   // one, two and three bars; under `some` it isn't shown
    float behind;             // and not when this far behind the closest one
    int most = 3;             // bars at the most
    int bars(float close) const { return std::min(most, close >= very ? 3 : close >= good ? 2 : 1); }
    /** 0 at `some`, 1 at `very`: to compare papers with pictures */
    float share(float close) const { return std::max(0.01f, (close - some) / (very - some)); }
    /** For a language the model knows less (Urdu): lower numbers mean as much, and it's never sure.
     *  Papers from 0.22: the right one is among the first three 64 times in 100, something wrong
     *  comes first 35 times, nothing 12 times (from 0.25: 52, 25 and 31) */
    Scale lessSure(float by) const { return {some - by, good - 0.05f, very - 0.04f, behind, 2}; }
};
inline constexpr Scale kPaperScale{0.30f, 0.38f, 0.46f, 0.16f};
inline constexpr Scale kPictureScale{0.25f, 0.33f, 0.42f, 0.14f};
// Like this one: the same dog on the same beach 0.59, the dog in the snow 0.47, the beach without it 0.40, others under 0.28
inline constexpr Scale kLikePaperScale{0.30f, 0.42f, 0.55f, 1};
inline constexpr Scale kLikePictureScale{0.30f, 0.42f, 0.54f, 1};
// … and then like the words too: the dog in the snow 0.50 for the dog on the beach "but in the snow"
inline constexpr Scale kLikeAndWordsScale{0.28f, 0.40f, 0.48f, 0.18f};
inline constexpr float kLikeShare = 0.45f;   // how much the picture counts beside the words
}
