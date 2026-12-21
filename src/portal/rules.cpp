#include "rules.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace portal
{
namespace
{
QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void writeJson(const QString &path, const QJsonObject &obj)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning("xdg-desktop-portal-zirah: can't write %s", qPrintable(path));
        return;
    }
    // What the person allowed is their business only
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    f.commit();
}
}

QString Rules::rulesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/screen-apps.json");
}

QString Rules::historyPath()
{
    // XDG_STATE_HOME has no QStandardPaths name
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (state.isEmpty() || !QDir::isAbsolutePath(state)) state = QDir::homePath() + QStringLiteral("/.local/state");
    return state + QStringLiteral("/zirah/screen-apps-history.json");
}

QString Rules::rule(const QString &key)
{
    if (key.isEmpty()) return QStringLiteral("ask");
    return readJson(rulesPath()).value(key).toString() == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("ask");
}

void Rules::setRule(const QString &key, const QString &rule)
{
    if (key.isEmpty()) return;
    QJsonObject all = readJson(rulesPath());
    const QString value = rule == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("ask");
    if (all.value(key).toString() == value) return;
    all.insert(key, value);
    writeJson(rulesPath(), all);
}

QJsonObject Rules::history(const QString &key)
{
    if (key.isEmpty()) return {};
    return readJson(historyPath()).value(key).toObject();
}

void Rules::remember(const QString &key, const QString &name, const QString &icon, const QString &exe,
                     const QString &what, const QJsonObject &last)
{
    if (key.isEmpty()) return;
    QJsonObject all = readJson(historyPath());
    QJsonObject entry = all.value(key).toObject();
    entry.insert(QStringLiteral("name"), name);
    entry.insert(QStringLiteral("icon"), icon);
    entry.insert(QStringLiteral("exe"), exe);
    entry.insert(QStringLiteral("what"), what);
    entry.insert(QStringLiteral("when"), QDateTime::currentSecsSinceEpoch());
    if (!last.isEmpty()) entry.insert(QStringLiteral("last"), last);
    all.insert(key, entry);
    writeJson(historyPath(), all);
}
}
