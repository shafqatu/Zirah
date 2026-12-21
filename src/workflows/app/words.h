#pragma once
// Times, counts and starters in plain words for Zirah Workflows' window.
#include <QDateTime>
#include <QLocale>
#include <QString>

namespace words
{
// "today 11:20", "yesterday 9:41", "Wed 18:05", "Fri 27 Nov"; long: "today at 13:02"
inline QString when(qint64 ms, bool longForm)
{
    if (ms <= 0) return {};
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms);
    const QDate d = t.date(), today = QDate::currentDate();
    const QString hm = t.time().toString(QStringLiteral("H:mm"));
    if (d == today) return longForm ? QStringLiteral("today at ") + hm : QStringLiteral("today ") + hm;
    if (d == today.addDays(-1)) return longForm ? QStringLiteral("yesterday at ") + hm : QStringLiteral("yesterday ") + hm;
    if (d.daysTo(today) < 7) return QLocale::c().dayName(d.dayOfWeek(), QLocale::ShortFormat) + u' ' + hm;
    return d.toString(QStringLiteral("ddd d MMM"));
}

inline QString byText(const QString &by)
{
    if (by == QLatin1String("drop")) return QStringLiteral("dropped on its icon");
    if (by == QLatin1String("files")) return QStringLiteral("right-click in Files");
    if (by == QLatin1String("folder")) return QStringLiteral("new files in its folder");
    if (by == QLatin1String("usb")) return QStringLiteral("a USB drive");
    if (by == QLatin1String("times")) return QStringLiteral("Zirah Jobs, on time");
    if (by == QLatin1String("login")) return QStringLiteral("logging in");
    if (by == QLatin1String("wifi")) return QStringLiteral("joining Wi-Fi");
    if (by == QLatin1String("again")) return QStringLiteral("run again from where it stopped");
    return QStringLiteral("you");
}

inline QString filesText(int n) { return n == 1 ? QStringLiteral("1 file") : QStringLiteral("%1 files").arg(n); }

inline QString duration(qint64 ms)
{
    if (ms < 0) return {};
    if (ms < 1000) return QStringLiteral("under a second");
    if (ms < 60000) return QStringLiteral("%1 s").arg(ms / 1000);
    return QStringLiteral("%1 min %2 s").arg(ms / 60000).arg((ms / 1000) % 60);
}
}
