#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// A page's words in passages small enough to mean one thing: whole paragraphs
// together up to about 700 letters, a longer one cut between sentences.
#include <QList>
#include <QString>

namespace zirah::meaning
{
struct Passage
{
    int at = 0, length = 0;   // in the page's text
};
QList<Passage> passages(const QString &text);
/** A passage's own sentences, for marking the closest one */
QList<Passage> sentences(const QString &text, int at, int length);
/** A very long file: its beginning whole, then places spread over the rest */
constexpr int kMostPassages = 48;
QList<int> spread(int count, int most = kMostPassages);
}
