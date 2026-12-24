// A name for a folder Lend makes ("Alex’s things", "Alex’s things · 12 Dec"),
// for zirah-lendd (the owner's kept folder) and the shell (the copy on a
// stick). Header only, so the service and every client share one rule.
#pragma once

#include <QString>

namespace lend {

// Without the marks that only set text's direction (the translations wrap
// names in them for Arabic, Urdu, Pashto and Hindi, and some languages' dates
// carry them), with controls as spaces and "/" as "-"; "" when nothing is left,
// it would be hidden (a leading dot) or it is longer than 100 characters.
// Joiners stay: Urdu and Hindi spell with them.
inline QString folderName(const QString &name)
{
    QString n;
    n.reserve(name.size());
    for (const QChar c : name) {
        const char16_t u = c.unicode();
        if (u == 0x061C || u == 0x200E || u == 0x200F || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069))
            continue;
        n += c.category() == QChar::Other_Control ? QChar(u' ') : c == u'/' ? QChar(u'-') : c;
    }
    n = n.simplified();
    if (n.startsWith(u'.') || n.size() > 100) return {};
    return n;
}

} // namespace lend
