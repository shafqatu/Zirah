#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
QJsonObject defaults()
{
    return {
        {"on", true},
        {"find", QJsonObject{{"apps", true}, {"settings", true}, {"names", true}, {"inside", true}, {"sums", true}, {"recent", true}}},
        {"kinds", QJsonObject{{"text", true}, {"pdf", true}, {"office", true}, {"code", true}, {"ebook", true}, {"photo", true},
                              {"music", true}, {"places", false}, {"ocr", false}}},
        {"leftOut", QJsonArray{}},
        {"namesOnly", QJsonArray{}},
        {"recentDays", 30},
        {"battery", "below50"},
        {"notBusy", true},
        {"pauseFullscreen", true},
        {"pausedUntil", 0},
        {"meaning", QJsonObject{{"words", false}, {"pictures", false}, {"mains", true}, {"away", true}, {"paused", false}}},
    };
}

QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray())
        if (x.isString() && !x.toString().trimmed().isEmpty()) out << x.toString().trimmed();
    return out;
}
}

Settings::Settings() { load(); }

QString Settings::path()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/search.json");
}

void Settings::load()
{
    m_all = defaults();
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject saved = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        if (!m_all.contains(it.key())) continue;
        if (m_all.value(it.key()).isObject() && it.value().isObject()) {
            QJsonObject merged = m_all.value(it.key()).toObject();
            const QJsonObject mine = it.value().toObject();
            for (auto j = mine.begin(); j != mine.end(); ++j)
                if (merged.contains(j.key())) merged.insert(j.key(), j.value());
            m_all.insert(it.key(), merged);
        } else if (m_all.value(it.key()).type() == it.value().type()) {
            m_all.insert(it.key(), it.value());
        }
    }
}

bool Settings::save() const
{
    QDir().mkpath(QFileInfo(path()).absolutePath());
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(m_all).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString Settings::set(const QString &key, const QJsonValue &value)
{
    const QStringList parts = key.split(QLatin1Char('.'));
    const QJsonObject d = defaults();
    if (parts.size() == 2) {
        QJsonObject group = m_all.value(parts[0]).toObject();
        if (!d.value(parts[0]).isObject() || !group.contains(parts[1])) return QStringLiteral("No such setting: %1").arg(key);
        if (!value.isBool()) return QStringLiteral("%1 is on or off").arg(key);
        group.insert(parts[1], value);
        m_all.insert(parts[0], group);
    } else if (key == QLatin1String("leftOut") || key == QLatin1String("namesOnly")) {
        if (!value.isArray()) return QStringLiteral("%1 is a list of folders").arg(key);
        QJsonArray tidy;
        for (const QString &s : strings(value))
            if (!tidy.contains(shorten(s))) tidy.append(shorten(s));
        m_all.insert(key, tidy);
    } else if (key == QLatin1String("recentDays")) {
        const int days = value.toInt(-1);
        if (days != 0 && days != 7 && days != 30 && days != 90) return QObject::tr("Recent things are kept 7, 30 or 90 days, or not at all");
        m_all.insert(key, days);
    } else if (key == QLatin1String("battery")) {
        const QString v = value.toString();
        if (v != QLatin1String("keep") && v != QLatin1String("below50") && v != QLatin1String("always")) return QStringLiteral("keep, below50 or always");
        m_all.insert(key, v);
    } else if (key == QLatin1String("on") || key == QLatin1String("notBusy") || key == QLatin1String("pauseFullscreen")) {
        if (!value.isBool()) return QStringLiteral("%1 is on or off").arg(key);
        m_all.insert(key, value);
    } else if (key == QLatin1String("pausedUntil")) {
        m_all.insert(key, value.toDouble(0));
    } else {
        return QStringLiteral("No such setting: %1").arg(key);
    }
    return save() ? QString() : QObject::tr("The settings couldn’t be saved.");
}

bool Settings::reads(const QString &group) const
{
    if (!finds(QStringLiteral("inside"))) return group == QLatin1String("photo") || group == QLatin1String("music")
                                                     ? m_all.value("kinds").toObject().value(group).toBool(true)
                                                     : false;
    return m_all.value("kinds").toObject().value(group).toBool(group != QLatin1String("places") && group != QLatin1String("ocr"));
}

QStringList Settings::leftOut() const
{
    QStringList out;
    for (const QString &s : strings(m_all.value("leftOut"))) out << expand(s);
    return out;
}

QStringList Settings::namesOnly() const
{
    QStringList out;
    for (const QString &s : strings(m_all.value("namesOnly"))) out << expand(s);
    return out;
}

QString Settings::expand(const QString &p)
{
    if (p == QLatin1String("~")) return QDir::homePath();
    if (p.startsWith(QLatin1String("~/"))) return QDir::homePath() + p.mid(1);
    return p;
}

QString Settings::shorten(const QString &p)
{
    const QString home = QDir::homePath();
    if (p == home) return QStringLiteral("~");
    if (p.startsWith(home + QLatin1Char('/'))) return QLatin1Char('~') + p.mid(home.size());
    return p;
}
