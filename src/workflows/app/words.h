#pragma once
// Times, counts and starters in plain words for Zirah Workflows' window, in
// the person's language (the "workflows" texts, as the runner's).
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QString>

namespace words
{
inline QString tr(const char *s, const char *c = nullptr, int n = -1) { return QCoreApplication::translate("workflows", s, c, n); }

// "today 11:20", "yesterday 9:41", "Wed 18:05", "Fri 27 Nov"; long: "today at 13:02"
inline QString when(qint64 ms, bool longForm)
{
    if (ms <= 0) return {};
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms);
    const QDate d = t.date(), today = QDate::currentDate();
    const QString hm = QLocale().toString(t.time(), QStringLiteral("H:mm"));
    if (d == today) return (longForm ? tr("today at %1") : tr("today %1")).arg(hm);
    if (d == today.addDays(-1)) return (longForm ? tr("yesterday at %1") : tr("yesterday %1")).arg(hm);
    if (d.daysTo(today) < 7) return QLocale().dayName(d.dayOfWeek(), QLocale::ShortFormat) + u' ' + hm;
    return QLocale().toString(d, QStringLiteral("ddd d MMM"));
}

// What started a run, as the Runs page says it
inline QString byText(const QString &by)
{
    if (by == QLatin1String("drop")) return tr("dropped on its icon");
    if (by == QLatin1String("files")) return tr("right-click in Files");
    if (by == QLatin1String("folder")) return tr("files changed in its folder");
    if (by == QLatin1String("usb")) return tr("a drive plugged in");
    if (by == QLatin1String("phone")) return tr("an iPhone plugged in");
    if (by == QLatin1String("times")) return tr("Zirah Jobs, on time");
    if (by == QLatin1String("login")) return tr("logging in");
    if (by == QLatin1String("wifi")) return tr("the Wi-Fi network");
    if (by == QLatin1String("vpn")) return tr("the VPN");
    if (by == QLatin1String("online")) return tr("back online");
    if (by == QLatin1String("wake")) return tr("waking up or unlocking");
    if (by == QLatin1String("arrive")) return tr("files arriving");
    if (by == QLatin1String("shortcut")) return tr("its keyboard shortcut");
    if (by == QLatin1String("search")) return tr("Search");
    if (by == QLatin1String("bar")) return tr("the top bar");
    if (by == QLatin1String("terminal")) return tr("the terminal");
    if (by == QLatin1String("hook")) return tr("its web hook");
    if (by == QLatin1String("again")) return tr("run again from where it stopped");
    return tr("you");
}

// A text that counts ("%n file(s)"): with no translation (English), its
// own English form, "1 file" or "3 files"
inline QString counted(const char *text, int n)
{
    QString s = tr(text, nullptr, n);
    if (s.contains(QLatin1String("(s)"))) s.replace(QLatin1String("(s)"), n == 1 ? QString() : QStringLiteral("s"));
    return s;
}
inline QString filesText(int n) { return counted(QT_TRANSLATE_N_NOOP("workflows", "%n file(s)"), n); }

inline QString duration(qint64 ms)
{
    if (ms < 0) return {};
    if (ms < 1000) return tr("under a second");
    if (ms < 60000) return tr("%1 s").arg(QLocale().toString(ms / 1000));
    if (ms < 3600000) return tr("%1 min %2 s").arg(ms / 60000).arg((ms / 1000) % 60);
    return tr("%1 h %2 min").arg(ms / 3600000).arg((ms / 60000) % 60);
}
// "1.2 s", "18 s", "3 min 12 s": short, for a column
inline QString shortDuration(qint64 ms)
{
    if (ms < 0) return {};
    if (ms < 10000) return tr("%1 s").arg(QLocale().toString(ms / 1000.0, 'f', 1));
    if (ms < 60000) return tr("%1 s").arg(ms / 1000);
    if (ms < 3600000) return tr("%1 m %2 s").arg(ms / 60000).arg((ms / 1000) % 60);
    return tr("%1 h %2").arg(ms / 3600000).arg((ms / 60000) % 60, 2, 10, QLatin1Char('0'));
}
}
