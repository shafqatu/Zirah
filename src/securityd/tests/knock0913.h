// Zirah 0.9.13's security service and the paired apps it keeps, for
// tst_remotesecond's going back and forth with 0.9.14's knock secrets: copied
// as they are from 8548c1f6 (src/securityd/remote.cpp), only made free
// functions over its m_apps (taken and given back), with the logging and
// "changed" signals left out:
//   load: line 144 ("apps" as saved, nothing checked)
//   saved: lines 155-162 (the nine keys it writes, the rest as it was)
//   forgetUnused: lines 764-787 (who is connected: given), kUnusedSeconds line 35
//   paired: lines 832-837 (the entry it makes when an app pairs again)
//   forgetApp: lines 848-862
//   setAppMay: lines 865-883
//   the door's look (when each app was last used): lines 926-940
// It never touches a file in /var/lib/zirah-security/remote but its own
// <uid>.json and <uid>.second (lines 188, 369, 888, 898): nothing to copy.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <algorithm>

namespace knock0913 {

constexpr qint64 kUnusedSeconds = 183LL * 24 * 3600;

inline QJsonObject load(const QJsonObject &saved)
{
    return saved.value(QLatin1String("apps")).toObject();
}

inline QJsonObject saved(const QJsonObject &was, const QJsonObject &m_apps)
{
    QJsonObject out;
    for (const char *key : {"login", "desktop", "trusted", "held", "comeBack", "endAfter", "second", "relay"})
        if (was.contains(QLatin1String(key))) out.insert(QLatin1String(key), was.value(QLatin1String(key)));
    out.insert(QStringLiteral("apps"), m_apps);
    return out;
}

inline QJsonArray appsOf(const QJsonObject &m_apps, uint uid)
{
    return m_apps.value(QString::number(uid)).toArray();
}

inline void forgetUnused(QJsonObject &m_apps, qint64 t, const QStringList &connected)
{
    for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
        QJsonArray apps = it.value().toArray();
        for (qsizetype i = apps.size() - 1; i >= 0; --i) {
            const QJsonObject a = apps.at(i).toObject();
            const qint64 last = std::max(a.value(QLatin1String("since")).toInteger(), a.value(QLatin1String("used")).toInteger());
            if (t - last < kUnusedSeconds) continue;
            if (connected.contains(a.value(QLatin1String("ed25519")).toString())) continue;
            apps.removeAt(i);
        }
        *it = apps;
    }
}

inline void paired(QJsonObject &m_apps, uint uid, const QString &ed, const QString &mldsa, const QString &name, const QString &system, const QString &m_pairMay, qint64 now)
{
    QJsonArray apps = appsOf(m_apps, uid);
    for (qsizetype i = apps.size() - 1; i >= 0; --i)
        if (apps.at(i).toObject().value(QLatin1String("ed25519")).toString() == ed) apps.removeAt(i);
    apps.append(QJsonObject{{"ed25519", ed}, {"mldsa", mldsa}, {"name", name.isEmpty() ? QStringLiteral("An app") : name}, {"system", system},
                            {"may", m_pairMay}, {"since", now}});
    m_apps.insert(QString::number(uid), apps);
}

inline bool forgetApp(QJsonObject &m_apps, const QString &key)
{
    for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
        QJsonArray apps = it.value().toArray();
        for (qsizetype i = 0; i < apps.size(); ++i) {
            const QJsonObject a = apps.at(i).toObject();
            if (a.value(QLatin1String("ed25519")).toString() != key) continue;
            apps.removeAt(i);
            *it = apps;
            return true;
        }
    }
    return false;
}

inline bool setAppMay(QJsonObject &m_apps, const QString &key, const QString &may)
{
    const QString m = may == QLatin1String("see") ? QStringLiteral("see") : QStringLiteral("use");
    for (auto it = m_apps.begin(); it != m_apps.end(); ++it) {
        QJsonArray apps = it.value().toArray();
        for (qsizetype i = 0; i < apps.size(); ++i) {
            QJsonObject a = apps.at(i).toObject();
            if (a.value(QLatin1String("ed25519")).toString() != key) continue;
            if (a.value(QLatin1String("may")).toString() == m) return true;
            a.insert(QStringLiteral("may"), m);
            apps.replace(i, a);
            *it = apps;
            return true;
        }
    }
    return false;
}

// The door says who is connected: each one's "used", to the hour
inline void used(QJsonObject &m_apps, uint uid, const QJsonArray &sessions, qint64 now)
{
    bool used = false;
    QJsonArray apps = appsOf(m_apps, uid);
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject a = apps.at(i).toObject();
        for (const QJsonValue &s : std::as_const(sessions)) {
            if (s.toObject().value(QLatin1String("key")).toString() != a.value(QLatin1String("ed25519")).toString()) continue;
            if (now - a.value(QLatin1String("used")).toInteger() < 3600) break;
            a.insert(QStringLiteral("used"), now);
            apps.replace(i, a);
            used = true;
            break;
        }
    }
    if (used) m_apps.insert(QString::number(uid), apps);
}

}
