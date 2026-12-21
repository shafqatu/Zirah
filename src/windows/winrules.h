// Small text rules of Windows that zirah-windows follows (tests/tst_windows.cpp)
#pragma once

#include <QString>
#include <QStringList>

namespace zirahwindows
{
// Windows' command-line rules, enough for shortcuts' arguments
inline QStringList splitArgs(const QString &line)
{
    QStringList out;
    QString cur;
    bool quoted = false, any = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (c == u'\\') {
            int n = 0;
            while (i < line.size() && line[i] == u'\\') ++n, ++i;
            if (i < line.size() && line[i] == u'"') {
                cur += QString(n / 2, u'\\');
                if (n % 2) cur += u'"';
                else { quoted = !quoted; any = true; }
            } else {
                cur += QString(n, u'\\');
                --i;
            }
        } else if (c == u'"') {
            quoted = !quoted;
            any = true;
        } else if (c.isSpace() && !quoted) {
            if (!cur.isEmpty() || any) out << cur;
            cur.clear();
            any = false;
        } else cur += c;
    }
    if (!cur.isEmpty() || any) out << cur;
    return out;
}

// A registry file's escapes
inline QString regUnescape(const QString &s)
{
    QString out;
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == u'\\' && i + 1 < s.size()) out += s[++i];
        else out += s[i];
    }
    return out;
}

// The program a shell\open\command starts: "\"C:\\…\\x.exe\" \"%1\"" → C:\…\x.exe
inline QString commandProgram(const QString &cmd)
{
    const QString c = cmd.trimmed();
    if (c.startsWith(u'"')) return c.mid(1, c.indexOf(u'"', 1) - 1);
    const int exe = c.indexOf(QLatin1String(".exe"), 0, Qt::CaseInsensitive);
    return exe > 0 ? c.left(exe + 4) : c.section(u' ', 0, 0);
}

}
