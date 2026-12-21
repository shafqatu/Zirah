#include "watch.h"

#include <algorithm>

namespace jobs
{

QString unitPath(const QString &unit)
{
    QString out = QStringLiteral("/org/freedesktop/systemd1/unit/");
    const QByteArray name = unit.toUtf8();
    if (name.isEmpty()) return out + QLatin1Char('_');
    static const char hex[] = "0123456789abcdef";
    for (qsizetype i = 0; i < name.size(); ++i) {
        const uchar c = uchar(name[i]);
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool digit = c >= '0' && c <= '9';
        if (letter || (digit && i > 0)) out += QLatin1Char(char(c));
        else {
            out += QLatin1Char('_');
            out += QLatin1Char(hex[c >> 4]);
            out += QLatin1Char(hex[c & 15]);
        }
    }
    return out;
}

bool unitSignalMatters(const QString &unit, bool came, const Watched &w)
{
    if (!unit.endsWith(QLatin1String(".timer"))) return false;
    // A timer the list already has coming into memory again, or one it never
    // had leaving, changes nothing
    return came != w.timers.contains(unit);
}

bool jobSignalMatters(const QString &unit, const Watched &w)
{
    return w.units.contains(unit) || unit.endsWith(QLatin1String(".timer")) || unit.startsWith(QLatin1String("zirah-job-"));
}

bool UnitStates::changed(const QString &path, const QString &interface, const QVariantMap &values, const QStringList &invalidated)
{
    // What the window shows: running or not, the next and last times, how it went
    static const QHash<QString, QStringList> shown{
        {QStringLiteral("org.freedesktop.systemd1.Unit"), {QStringLiteral("ActiveState"), QStringLiteral("SubState"), QStringLiteral("LoadState")}},
        {QStringLiteral("org.freedesktop.systemd1.Timer"),
         {QStringLiteral("NextElapseUSecRealtime"), QStringLiteral("NextElapseUSecMonotonic"), QStringLiteral("LastTriggerUSec"), QStringLiteral("Result")}},
        {QStringLiteral("org.freedesktop.systemd1.Service"), {QStringLiteral("Result"), QStringLiteral("ExecMainStatus"), QStringLiteral("ExecMainCode")}}};
    const auto names = shown.constFind(interface);
    if (names == shown.cend()) return false;
    QVariantMap &seen = m_seen[path];
    bool any = false;
    for (const QString &name : *names) {
        const QString key = interface + QLatin1Char('.') + name;
        if (invalidated.contains(name)) {
            seen.remove(key);
            any = true;
            continue;
        }
        const auto v = values.constFind(name);
        if (v == values.cend()) continue;
        const auto was = seen.constFind(key);
        if (was == seen.cend() || *was != *v) {
            seen.insert(key, *v);
            any = true;
        }
    }
    return any;
}

qint64 lookAt(qint64 firstMs, qint64 latestMs, int quietMs, int mostMs)
{
    return std::min(latestMs + quietMs, firstMs + mostMs);
}

}
