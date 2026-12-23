// SPDX-License-Identifier: GPL-3.0-or-later
#include "repaircheckup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace doctor::repair
{
namespace
{
constexpr int kMostEvents = 50;
constexpr qsizetype kMostWords = 400;
}

QString checkupPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/doctor/repair-checkup.json");
}

QJsonObject read(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool write(const QJsonObject &all, const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(all).toJson(QJsonDocument::Indented));
    return f.commit();
}

QJsonObject withTest(QJsonObject all, const QString &test, QJsonObject result)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!result.contains(QLatin1String("at"))) result.insert(QStringLiteral("at"), now);
    for (auto it = result.begin(); it != result.end(); ++it)
        if (it.value().isString() && it.value().toString().size() > kMostWords) it.value() = it.value().toString().left(kMostWords);
    QJsonObject tests = all.value(QLatin1String("tests")).toObject();
    const QJsonObject was = tests.value(test).toObject();
    // The first result is what the computer came in with: it stays as "before"
    QJsonObject before = was.value(QLatin1String("before")).toObject();
    if (before.isEmpty() && !was.isEmpty()) {
        before = was;
        before.remove(QStringLiteral("before"));
    }
    const bool same = !before.isEmpty() && before.value(QLatin1String("value")) == result.value(QLatin1String("value"))
                      && before.value(QLatin1String("text")) == result.value(QLatin1String("text"));
    if (!before.isEmpty() && !same) result.insert(QStringLiteral("before"), before);
    tests.insert(test, result);
    all.insert(QStringLiteral("tests"), tests);
    all.insert(QStringLiteral("version"), 1);
    all.insert(QStringLiteral("updated"), now);
    return all;
}

QJsonObject withEvent(QJsonObject all, const QString &list, const QJsonObject &event)
{
    QJsonArray l = all.value(list).toArray();
    QJsonObject e = event;
    if (!e.contains(QLatin1String("at"))) e.insert(QStringLiteral("at"), QDateTime::currentSecsSinceEpoch());
    // Short words only (an error from fwupd can be long)
    for (auto it = e.begin(); it != e.end(); ++it)
        if (it.value().isString() && it.value().toString().size() > kMostWords) it.value() = it.value().toString().left(kMostWords);
    l.append(e);
    // zirah-lendd takes the file only under 256 KB: the newest updates are the ones kept
    while (l.size() > kMostEvents) l.removeFirst();
    all.insert(list, l);
    all.insert(QStringLiteral("version"), 1);
    all.insert(QStringLiteral("updated"), QDateTime::currentSecsSinceEpoch());
    return all;
}
}
