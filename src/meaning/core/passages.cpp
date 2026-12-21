// SPDX-License-Identifier: GPL-3.0-or-later
#include "passages.h"

namespace zirah::meaning
{
namespace
{
constexpr int kMost = 700;     // letters in a passage
constexpr int kLeast = 25;     // fewer letters and digits than this say too little by themselves
constexpr int kSentence = 280;

bool endsSentence(const QString &t, int i)
{
    const QChar c = t[i];
    switch (c.unicode()) {
    case u'.': case u'!': case u'?':
        // "3.5", "e.g.," and "No.4" go on
        return i + 1 >= t.size() || t[i + 1].isSpace() || t[i + 1] == u'"' || t[i + 1] == QChar(0x201d);
    case 0x061f: case 0x06d4: case 0x0964: case 0x3002: case 0xff01: case 0xff1f: case 0x2026: return true;   // ؟ ۔ । 。 ！ ？ …
    default: return false;
    }
}

int letters(const QString &t, int at, int length)
{
    int n = 0;
    for (int i = at; i < at + length; ++i)
        if (t[i].isLetterOrNumber()) ++n;
    return n;
}

void trim(const QString &t, int *at, int *end)
{
    while (*at < *end && t[*at].isSpace()) ++*at;
    while (*end > *at && t[*end - 1].isSpace()) --*end;
}

// Where to cut `from`…`end` at `most` letters at the latest: after a sentence, a line, a word, or right there
int cut(const QString &t, int from, int end, int most)
{
    if (end - from <= most) return end;
    const int last = from + most, early = from + most / 3;
    for (int i = last - 1; i > early; --i)
        if (endsSentence(t, i) || t[i] == u'\n') return i + 1;
    for (int i = last - 1; i > early; --i)
        if (t[i].isSpace()) return i + 1;
    // Never between the halves of one character
    return t[last].isLowSurrogate() ? last - 1 : last;
}
}

QList<Passage> passages(const QString &text)
{
    QList<Passage> out;
    const int size = int(text.size());
    int start = -1, stop = -1;   // the passage being put together
    auto close = [&] {
        if (start < 0) return;
        int a = start, b = stop;
        trim(text, &a, &b);
        // A short bit at the end ("Page 2", a signature) goes with the one before when it fits
        if (b > a && letters(text, a, b - a) < kLeast && !out.isEmpty() && a - (out.last().at + out.last().length) < 4 && b - out.last().at <= kMost + 100)
            out.last().length = b - out.last().at;
        else if (b > a && letters(text, a, b - a) >= kLeast / 2)
            out.append({a, b - a});
        start = stop = -1;
    };
    for (int at = 0; at < size;) {
        int end = int(text.indexOf(u'\n', at));
        if (end < 0) end = size;
        int a = at, b = end;
        trim(text, &a, &b);
        const bool gap = a == b;   // an empty line: what follows is likely something else
        if (gap) {
            if (start >= 0 && stop - start > kMost / 2) close();
        } else if (b - a > kMost) {
            close();
            for (int from = a; from < b;) {
                const int to = cut(text, from, b, kMost);
                start = from;
                stop = to;
                close();
                from = to;
            }
        } else {
            if (start >= 0 && b - start > kMost) close();
            if (start < 0) start = a;
            stop = b;
        }
        at = end + 1;
    }
    close();
    return out;
}

QList<Passage> sentences(const QString &text, int at, int length)
{
    QList<Passage> out;
    const int end = qMin(int(text.size()), at + length);
    at = qBound(0, at, end);
    int from = at;
    auto add = [&](int a, int b) {
        trim(text, &a, &b);
        if (b <= a) return;
        if (letters(text, a, b - a) < 12 && !out.isEmpty() && b - out.last().at <= kSentence) out.last().length = b - out.last().at;
        else out.append({a, b - a});
    };
    for (int i = at; i < end; ++i) {
        if (text[i] == u'\n') {
            // A line that goes on on the next one (a wrapped e-mail) isn't an end
            const bool wraps = i + 1 < end && text[i + 1].isLower() && i > from && !endsSentence(text, i - 1);
            if (wraps && i - from < kSentence) continue;
            add(from, i);
            from = i + 1;
        } else if (endsSentence(text, i) || i - from >= kSentence) {
            add(from, i + 1);
            from = i + 1;
        }
    }
    add(from, end);
    return out;
}

QList<int> spread(int count, int most)
{
    QList<int> out;
    if (count <= most) {
        for (int i = 0; i < count; ++i) out << i;
        return out;
    }
    const int first = most / 2, rest = most - first;
    for (int i = 0; i < first; ++i) out << i;
    for (int i = 0; i < rest; ++i) out << first + int(qint64(i) * (count - first) / rest);
    return out;
}
}
