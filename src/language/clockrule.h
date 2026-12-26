#pragma once
// 12 or 24 hours (docs/design.md, "The clock"): every clock follows the
// person's formats (Control Panel › Language & Region) until they choose, and
// their own choice always wins (the user's pick, 25 Dec 2026). American English
// "3:16 AM", British English and German "03:16"; the sign-in screen, which
// can't read anyone's choice, follows the computer's language.
//
// The choice is shell.json's "clock.hours" (prefs): "24", "12", or "auto" for
// none. 0.9.8 and before kept "clock.24h", true for everyone who never chose
// (the shell writes every setting down with its default), so there only false
// was a choice: true reads as none.
//
// Header only, Qt Core only: Weather's core library, which links nothing of
// Zirah's, reads it too.
#include <QLocale>
#include <QString>
#include <QVariant>

namespace zirah::clockrule
{
/** "24", "12" or "auto", from "clock.hours" and, for settings from before
 *  0.9.9, "clock.24h". */
inline QString choice(const QVariant &hours, const QVariant &old24 = {})
{
    const QString h = hours.toString();
    if (h == QLatin1String("24") || h == QLatin1String("12") || h == QLatin1String("auto")) return h;
    if (old24.typeId() == QMetaType::Bool && !old24.toBool()) return QStringLiteral("12");
    return QStringLiteral("auto");
}

/** A language's own clock is 12-hour: its short time has AM/PM ("h:mm AP" in
 *  American English, "AP h:mm" in Korean), outside 'quoted words'. */
inline bool twelveHourLanguage(const QLocale &formats)
{
    const QString f = formats.timeFormat(QLocale::ShortFormat);
    bool quoted = false;
    for (const QChar c : f) {
        if (c == u'\'') quoted = !quoted;
        else if (!quoted && (c == u'a' || c == u'A')) return true;
    }
    return false;
}

/** The locale of the person's formats: Control Panel's ("de_DE.UTF-8"), else
 *  the session's LC_TIME, as src/language reads them (for programs without it). */
inline QLocale timeLocale(const QString &formats)
{
    QString s = formats.section(u'.', 0, 0);
    if (s.isEmpty())
        for (const char *v : {"LC_ALL", "LC_TIME", "LANG"})
            if (s = qEnvironmentVariable(v).section(u'.', 0, 0); !s.isEmpty()) break;
    // (C is plain English with a 24-hour clock: the computer's own, also for a
    // program that started in another language before English was put back)
    if (s == QLatin1String("C") || s == QLatin1String("POSIX")) return QLocale::c();
    return s.isEmpty() ? QLocale() : QLocale(s);
}

/** Whether the clock is a 24-hour one, for this choice and these formats. */
inline bool twentyFour(const QString &choice, const QLocale &formats)
{
    return choice == QLatin1String("24") || (choice != QLatin1String("12") && !twelveHourLanguage(formats));
}

/** Hours and minutes in QLocale's letters: "HH:mm" ("H:mm" without the
 *  leading zero); for 12 hours the language's own short time ("h:mm AP" in
 *  American English, "AP h:mm" in Korean), or "h:mm ap" for a language that
 *  has none. With `seconds`, ":ss" after the minutes. */
inline QString format(bool h24, const QLocale &formats, bool leadingZero = true, bool seconds = false)
{
    QString f;
    if (h24) f = leadingZero ? QStringLiteral("HH:mm") : QStringLiteral("H:mm");
    else if (!twelveHourLanguage(formats)) f = QStringLiteral("h:mm ap");
    else {
        f = formats.timeFormat(QLocale::ShortFormat);
        f.replace(QStringLiteral("hh"), QStringLiteral("h"));
        // (a short time has no seconds, but not every language's says so)
        f.replace(QStringLiteral(":ss"), QString()).replace(QStringLiteral(":s"), QString());
        f = f.trimmed();
    }
    if (seconds) f.replace(f.indexOf(QStringLiteral("mm")), 2, QStringLiteral("mm:ss"));
    return f;
}
}
