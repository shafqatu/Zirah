#pragma once
// Zirah Remote for work, the shell's side of the rules (src/remote/CONTRACT.md
// "Rules"), and what the company's log is told of what went across: how many
// and how big, never what. Plain, so the tests reach it (make tests APP=remoteparts)
#include <QByteArray>
#include <QList>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <cstring>
#include <map>

namespace remoteparts
{
// The parts the rules can turn off, as the line names them
inline const QStringList &names()
{
    static const QStringList n = {QStringLiteral("clipboard"), QStringLiteral("copy-from"), QStringLiteral("copy-to"),
                                  QStringLiteral("files"),     QStringLiteral("send"),      QStringLiteral("print"),
                                  QStringLiteral("sound"),     QStringLiteral("mic")};
    return n;
}

// Copying one way off: to this Zirah ("copy-to") or from it ("copy-from");
// "clipboard" is both ways
inline bool copyOff(const QStringList &off, bool toHere)
{
    return off.contains(QStringLiteral("clipboard")) || off.contains(toHere ? QStringLiteral("copy-to") : QStringLiteral("copy-from"));
}

// The list with copying said every way it can be ("clipboard" as both ways,
// both ways as "clipboard"), so one list compares with another
inline QStringList expanded(const QStringList &off)
{
    QStringList out = off;
    const bool to = copyOff(off, true), from = copyOff(off, false);
    if (to && !out.contains(QStringLiteral("copy-to"))) out << QStringLiteral("copy-to");
    if (from && !out.contains(QStringLiteral("copy-from"))) out << QStringLiteral("copy-from");
    if (to && from && !out.contains(QStringLiteral("clipboard"))) out << QStringLiteral("clipboard");
    return out;
}

// The security service's desktop.rules.off: only names of parts, each once
inline QStringList offOf(const QVariant &off)
{
    QStringList out;
    for (const QVariant &v : off.toList())
        if (names().contains(v.toString()) && !out.contains(v.toString())) out << v.toString();
    return out;
}

// What the line and the app agreed on, less what the rules turn off (the
// line offers none of them; here none is taken even if it came)
inline QStringList allowed(const QStringList &desk, const QStringList &off)
{
    QStringList out;
    for (const QString &n : desk)
        if (!off.contains(n)) out << n;
    return out;
}

// Those off now that weren't (copying compared every way it can be said)
inline QStringList newlyOff(const QStringList &was, const QStringList &now)
{
    const QStringList w = expanded(was);
    QStringList out;
    for (const QString &n : expanded(now))
        if (!w.contains(n)) out << n;
    return out;
}

// Pages in a PDF as it goes by, piece by piece: each "/Type /Page" (never
// "/Pages"), split across pieces or not. A PDF that keeps its pages in
// packed streams says none plainly: 0 then, and the log says the size only
struct PageCount {
    QByteArray tail;
    int pages = 0;
    void add(const char *data, qsizetype n)
    {
        static const auto white = [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == '\f' || c == '\0'; };
        static const auto delimiter = [](char c) { return white(c) || std::strchr("()<>[]{}/%", c) != nullptr; };
        const QByteArray b = tail + QByteArray(data, n);
        qsizetype keep = std::max<qsizetype>(0, b.size() - 5), i = 0;
        while ((i = b.indexOf("/Type", i)) >= 0) {
            qsizetype j = i + 5;
            while (j < b.size() && white(b.at(j)) && j - i < 64) ++j;
            if (j + 6 > b.size()) {
                // (not all here yet: looked at again with the next piece)
                keep = std::min(keep, i);
                break;
            }
            if (std::memcmp(b.constData() + j, "/Page", 5) == 0 && delimiter(b.at(j + 5))) ++pages;
            i = j;
        }
        // (at most what could still be a "/Type" cut short, and never a
        // long run of spaces: a page of them doesn't grow the tail)
        tail = b.mid(std::max(keep, b.size() - 70));
    }
};

// Each connection's own parts off: taken at let-in, and each the rules turn
// off since, never fewer (one turned on again is for connections from then;
// the review's L9). With `now`, the stricter of the two
inline QStringList offFor(const QStringList &own, const QStringList &now)
{
    QStringList out = own;
    for (const QString &n : now)
        if (!out.contains(n)) out << n;
    return out;
}

// One connection's clipboard (remoteclip.h), without the clipboard itself, so
// the tests have it (the review's M2, L9): the ways the rules let, the messages
// from its screen's program as they come (a u32 length, a kind, the body) and
// those waiting to go to it
struct ClipWays {
    // src/remotedesktop/media.h, clip::
    static constexpr uint8_t kPut = 0x01, kCopied = 0x02, kSet = 0x03;
    static constexpr qsizetype kMostMessage = (qsizetype(16) << 20) + 16;
    static constexpr qsizetype kMostWaiting = 3 * kMostMessage;   // to a screen's program that isn't reading: no more

    // (one not known: neither way)
    bool toHere = false, fromHere = false;
    QByteArray in;              // come, not yet a whole message
    QList<QByteArray> out;      // whole messages to go; `sentOfFirst` of the first gone already
    qsizetype sentOfFirst = 0;

    // A copy from the app may go on this clipboard / one made here to the app
    bool mayPut() const { return toHere; }
    bool mayCopy() const { return fromHere; }

    // The whole messages in `in`, taken out: the copies put (their bodies, in
    // order). False: one that can't be (the connection is dropped)
    bool whole(QList<QByteArray> *puts)
    {
        while (in.size() >= 5) {
            const quint32 len = quint32(quint8(in[0])) << 24 | quint32(quint8(in[1])) << 16 | quint32(quint8(in[2])) << 8 | quint8(in[3]);
            if (len == 0 || qsizetype(len) > kMostMessage) return false;
            if (in.size() < qsizetype(4 + len)) break;
            if (uint8_t(in[4]) == kPut && len >= 7) puts->append(in.mid(5, len - 1));
            in.remove(0, 4 + len);
        }
        return true;
    }

    qsizetype waiting() const
    {
        qsizetype n = -sentOfFirst;
        for (const QByteArray &m : out) n += m.size();
        return n;
    }

    // A message to go, unless too much waits already
    bool queue(uint8_t kind, const QByteArray &body)
    {
        if (waiting() > kMostWaiting) return false;
        QByteArray m(5, '\0');
        const quint32 len = quint32(body.size() + 1);
        for (int i = 0; i < 4; ++i) m[i] = char(len >> (24 - 8 * i));
        m[4] = char(kind);
        out << m + body;
        return true;
    }

    // What goes next, and that n bytes of it went
    const char *next() const { return out.isEmpty() ? nullptr : out.first().constData() + sentOfFirst; }
    qsizetype nextSize() const { return out.isEmpty() ? 0 : out.first().size() - sentOfFirst; }
    void sent(qsizetype n)
    {
        while (n > 0 && !out.isEmpty()) {
            const qsizetype left = out.first().size() - sentOfFirst;
            if (n < left) {
                sentOfFirst += n;
                return;
            }
            n -= left;
            out.removeFirst();
            sentOfFirst = 0;
        }
    }

    // The rules turned a way off: none that way from now, and copies made here
    // waiting to go to the app go too (one partly gone already goes on, or its
    // screen's program would read the next as part of it: the line drops it,
    // as it drops every copy to the app while copying from here is off)
    void turnOff(bool to, bool from)
    {
        if (to) toHere = false;
        if (!from) return;
        fromHere = false;
        for (qsizetype i = out.size() - 1; i >= (sentOfFirst > 0 ? 1 : 0); --i)
            if (out[i].size() >= 5 && uint8_t(out[i][4]) == kCopied) out.removeAt(i);
    }
};

// Pages or a file the line said "off" for after all of it went (their part
// turned off as they finished): the app may have had all of it already, and
// then its word comes after (door.rs word_after; the review's low 3). Kept
// a while, a few at most, for the log to say what happened
template <typename T>
struct AfterOff {
    static constexpr qint64 kKeepMs = 10 * 60 * 1000;
    static constexpr std::size_t kMost = 16;
    std::map<uint32_t, std::pair<qint64, T>> kept;

    void add(uint32_t n, const T &what, qint64 nowMs)
    {
        if (kept.size() >= kMost) kept.erase(kept.begin());
        kept[n] = {nowMs, what};
    }
    // A word on n: true (and *what) when it's one of these and the app had
    // it whole; either way it's gone from here. False for any other n
    bool word(uint32_t n, bool ok, T *what, bool *known = nullptr)
    {
        auto f = kept.find(n);
        if (known) *known = f != kept.end();
        if (f == kept.end()) return false;
        if (ok && what) *what = f->second.second;
        kept.erase(f);
        return ok;
    }
    void expire(qint64 nowMs)
    {
        for (auto i = kept.begin(); i != kept.end();) i = nowMs - i->second.first > kKeepMs ? kept.erase(i) : std::next(i);
    }
    bool empty() const { return kept.empty(); }
};
} // namespace remoteparts
