// SPDX-License-Identifier: GPL-3.0-or-later
#include "store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>

#include <algorithm>

namespace weekly
{
namespace
{
QString homeFolder()
{
    const QString test = qEnvironmentVariable("ZIRAH_WEEKLY_HOME");
    return test.isEmpty() ? QDir::homePath() : test;
}
QString under(const char *variable, const QString &home, const char *otherwise)
{
    // (with a home of its own, tests never reach the person's folders)
    const QString set = qEnvironmentVariableIsSet("ZIRAH_WEEKLY_HOME") ? QString() : qEnvironmentVariable(variable);
    return set.startsWith(u'/') ? set : home + QLatin1String(otherwise);
}
}

QStringList Settings::parts() const
{
    QStringList on;
    for (const QString &p : kParts) if (!off.contains(p)) on << p;
    return on;
}

Store::Store() : Store(QString()) {}

Store::Store(const QString &home)
{
    const QString h = home.isEmpty() ? homeFolder() : home;
    m_data = (home.isEmpty() ? under("XDG_DATA_HOME", h, "/.local/share") : h + QStringLiteral("/.local/share")) + QStringLiteral("/zirah/weekly");
    m_settings = (home.isEmpty() ? under("XDG_CONFIG_HOME", h, "/.config") : h + QStringLiteral("/.config")) + QStringLiteral("/zirah/weekly.json");
}

QJsonObject Store::read(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(16 * 1024 * 1024)).object();
}

bool Store::write(const QString &path, const QJsonObject &o)
{
    const QString folder = QFileInfo(path).path();
    if (!QDir().mkpath(folder)) return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

Settings Store::settings() const
{
    const QJsonObject o = read(m_settings);
    Settings s;
    const QString when = o.value(QLatin1String("when")).toString();
    if (when == QLatin1String("new") || when == QLatin1String("never")) s.when = when;
    for (const QJsonValue &v : o.value(QLatin1String("off")).toArray()) if (kParts.contains(v.toString())) s.off << v.toString();
    return s;
}

bool Store::saveSettings(const Settings &s) const
{
    return write(m_settings, QJsonObject{{"when", s.when}, {"off", QJsonArray::fromStringList(s.off)}});
}

static QString dayFile(const QString &data, const QDate &d) { return data + QStringLiteral("/days/") + d.toString(Qt::ISODate) + QStringLiteral(".json"); }
static QString weekFile(const QString &data, const Week &w) { return data + QStringLiteral("/weeks/") + w.key() + QStringLiteral(".json"); }

QJsonObject Store::day(const QDate &d) const { return d.isValid() ? read(dayFile(m_data, d)) : QJsonObject(); }

bool Store::saveDay(const QDate &d, const QJsonObject &o) const
{
    if (!d.isValid() || !write(dayFile(m_data, d), o)) return false;
    // The person's alone, the folder too
    for (const QString &f : {m_data, m_data + QStringLiteral("/days")})
        QFile::setPermissions(f, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return true;
}

QList<QDate> Store::days() const
{
    QList<QDate> out;
    for (const QString &n : QDir(m_data + QStringLiteral("/days")).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name))
        if (const QDate d = QDate::fromString(n.chopped(5), Qt::ISODate); d.isValid()) out << d;
    return out;
}

QJsonObject Store::week(const Week &w) const { return w.valid() ? read(weekFile(m_data, w)) : QJsonObject(); }

bool Store::saveWeek(const Week &w, const QJsonObject &o) const
{
    if (!w.valid() || !write(weekFile(m_data, w), o)) return false;
    QFile::setPermissions(m_data + QStringLiteral("/weeks"), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return true;
}

QList<Week> Store::weeks() const
{
    QList<Week> out;
    for (const QString &n : QDir(m_data + QStringLiteral("/weeks")).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name | QDir::Reversed))
        if (const Week w = Week::fromKey(n.chopped(5)); w.valid()) out << w;
    return out;
}

bool Store::removeWeek(const Week &w) const
{
    if (!w.valid()) return false;
    // And the days it was counted from, so it can't come back
    for (int i = 0; i < 7; ++i) QFile::remove(dayFile(m_data, w.monday().addDays(i)));
    return QFile::remove(weekFile(m_data, w));
}

QJsonObject Store::counter() const { return read(m_data + QStringLiteral("/counter.json")); }
bool Store::saveCounter(const QJsonObject &o) const { return write(m_data + QStringLiteral("/counter.json"), o); }

QJsonObject Store::seen() const { return read(seenFile()); }

bool Store::changeSeen(const std::function<void(QJsonObject &)> &change) const
{
    if (!QDir().mkpath(m_data)) return false;
    QLockFile lock(m_data + QStringLiteral("/seen.lock"));
    lock.setStaleLockTime(10000);
    if (!lock.tryLock(3000)) return false;
    QJsonObject o = read(seenFile());
    change(o);
    return write(seenFile(), o);
}

void Store::tidy(const QDate &today) const
{
    for (const QDate &d : days()) {
        // (a day from the future: the clock was wrong then)
        if (dayTooOld(d, today) || d > today.addDays(1)) { QFile::remove(dayFile(m_data, d)); continue; }
        if (d.daysTo(today) <= kNameDays) continue;
        QJsonObject o = day(d);
        if (dropNames(o, today)) saveDay(d, o);
    }
    for (const Week &w : weeks()) {
        if (weekTooOld(w, today)) { QFile::remove(weekFile(m_data, w)); continue; }
        if (w.monday().daysTo(today) <= kNameDays) continue;
        QJsonObject o = week(w);
        if (dropNames(o, today)) saveWeek(w, o);
    }
}

void Store::forgetNames(const QDate &today) const
{
    for (const QDate &d : days()) {
        QJsonObject o = day(d);
        if (dropNames(o, today, true)) saveDay(d, o);
    }
    for (const Week &w : weeks()) {
        QJsonObject o = week(w);
        if (dropNames(o, today, true)) saveWeek(w, o);
    }
}
}
