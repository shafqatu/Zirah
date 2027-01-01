#pragma once
// Zirah Remote for work, the shell's side of the rules (src/remote/CONTRACT.md
// "Rules"), and what the company's log is told of what went across: how many
// and how big, never what. Plain, so the tests reach it (make tests APP=remoteparts)
#include <QByteArray>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <cstring>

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
} // namespace remoteparts
