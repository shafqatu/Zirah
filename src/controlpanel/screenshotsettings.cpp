#include "screenshotsettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {
QString configDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah"); }
QString settingsPath() { return configDir() + QStringLiteral("/screenshot.json"); }
QString rulesPath() { return configDir() + QStringLiteral("/screen-apps.json"); }

QJsonObject readObject(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

// "~/Pictures/Screenshots" → the full path
QString expand(const QString &p)
{
    if (p == QLatin1String("~")) return QDir::homePath();
    if (p.startsWith(QLatin1String("~/"))) return QDir::homePath() + p.mid(1);
    return p;
}
// …and back, so the file reads the same on every account
QString tilde(const QString &path)
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + u'/')) return u'~' + path.mid(home.size());
    return path;
}
QString words(const QString &path)
{
    QString t = tilde(QDir::cleanPath(expand(path)));
    if (t.startsWith(QLatin1String("~/"))) t = t.mid(2);
    else if (t == QLatin1String("~")) return QObject::tr("Home");
    return t.split(u'/', Qt::SkipEmptyParts).join(QStringLiteral(" › "));
}

// An app's name and icon from its desktop entry (the portal knows apps by id)
QPair<QString, QString> desktopEntry(const QString &appId)
{
    const QString file = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, appId + QStringLiteral(".desktop"));
    QString name, icon;
    QFile f(file);
    if (!file.isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool main = false;
        for (const QByteArray &raw : f.readAll().split('\n')) {
            const QString line = QString::fromUtf8(raw).trimmed();
            if (line.startsWith(u'[')) { if (main) break; main = line == QLatin1String("[Desktop Entry]"); continue; }
            if (!main) continue;
            if (name.isEmpty() && line.startsWith(QLatin1String("Name="))) name = line.mid(5);
            else if (icon.isEmpty() && line.startsWith(QLatin1String("Icon="))) icon = line.mid(5);
        }
    }
    if (name.isEmpty()) name = appId.isEmpty() ? QObject::tr("Unknown app") : appId;
    return {name, icon};
}

// What each setting may be (the keys the Screenshot app reads)
const QStringList kSwitches{QStringLiteral("copyToo"), QStringLiteral("thumbnail"), QStringLiteral("shutterSound"),
                            QStringLiteral("pointer"), QStringLiteral("windowShadow"), QStringLiteral("showClicks"),
                            QStringLiteral("microphone"), QStringLiteral("appSound")};
const QHash<QString, QStringList> kChoices{
    {QStringLiteral("format"), {QStringLiteral("png"), QStringLiteral("jpeg"), QStringLiteral("webp")}},
    {QStringLiteral("recordFormat"), {QStringLiteral("mp4"), QStringLiteral("webm")}}};
const QHash<QString, QList<int>> kNumbers{{QStringLiteral("fps"), {30, 60}}, {QStringLiteral("timer"), {0, 3, 5, 10}}};

// A value as the file keeps it, or undefined when it can't be one
QJsonValue clean(const QString &key, const QJsonValue &v)
{
    if (kSwitches.contains(key)) return v.isBool() ? v : QJsonValue(QJsonValue::Undefined);
    if (kChoices.contains(key)) return kChoices.value(key).contains(v.toString()) ? v : QJsonValue(QJsonValue::Undefined);
    if (kNumbers.contains(key)) return v.isDouble() && kNumbers.value(key).contains(v.toInt(-1)) ? QJsonValue(v.toInt()) : QJsonValue(QJsonValue::Undefined);
    if (key == QLatin1String("saveFolder")) {
        // A folder in your home folder (made when the first picture is saved)
        const QString full = QDir::cleanPath(expand(v.toString()));
        if (!v.isString() || !full.startsWith(QDir::homePath() + u'/')) return QJsonValue(QJsonValue::Undefined);
        return tilde(full);
    }
    return QJsonValue(QJsonValue::Undefined);
}
}   // namespace

ScreenshotSettings::ScreenshotSettings(QObject *parent) : QObject(parent)
{
    load();
    // The app and the portal write their files as you use them (QSaveFile
    // replaces the file, so the folder is watched)
    QDir().mkpath(configDir());
    m_watch.addPath(configDir());
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] {
        const QJsonObject file = m_file, rules = m_rules;
        load();
        if (file != m_file || rules != m_rules) emit changed();
    });
}

// The Screenshot app's defaults (src/screenshot keeps the same ones)
QVariantMap ScreenshotSettings::defaults()
{
    // (Pictures by its name in the person's language: ~/Bilder/Screenshots in Swedish)
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString shots = tilde(pictures.startsWith(QDir::homePath() + u'/') ? pictures : QDir::homePath() + QStringLiteral("/Pictures"))
                          + QStringLiteral("/Screenshots");
    return {{QStringLiteral("saveFolder"), shots}, {QStringLiteral("format"), QStringLiteral("png")},
            {QStringLiteral("copyToo"), true}, {QStringLiteral("thumbnail"), true}, {QStringLiteral("shutterSound"), false},
            {QStringLiteral("pointer"), false}, {QStringLiteral("windowShadow"), true}, {QStringLiteral("timer"), 0},
            {QStringLiteral("recordFormat"), QStringLiteral("mp4")}, {QStringLiteral("fps"), 30}, {QStringLiteral("showClicks"), true},
            {QStringLiteral("microphone"), true}, {QStringLiteral("appSound"), true}};
}

void ScreenshotSettings::load()
{
    m_file = readObject(settingsPath());
    m_rules = readObject(rulesPath());
    QVariantList apps;
    for (auto it = m_rules.constBegin(); it != m_rules.constEnd(); ++it) {
        const auto [name, icon] = desktopEntry(it.key());
        const QString rule = it.value().toString() == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("ask");
        apps.append(QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("name"), name},
                                {QStringLiteral("icon"), icon}, {QStringLiteral("rule"), rule}});
    }
    std::sort(apps.begin(), apps.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    m_apps = apps;
}

QVariantMap ScreenshotSettings::settings() const
{
    QVariantMap out = defaults();
    for (auto it = out.begin(); it != out.end(); ++it) {
        const QJsonValue v = clean(it.key(), m_file.value(it.key()));
        if (!v.isUndefined()) it.value() = v.toVariant();
    }
    return out;
}

QString ScreenshotSettings::saveFolderText() const { return words(settings().value(QStringLiteral("saveFolder")).toString()); }

QString ScreenshotSettings::set(const QString &key, const QVariant &value)
{
    if (!defaults().contains(key)) return tr("That isn’t a setting.");
    const QJsonValue v = clean(key, QJsonValue::fromVariant(value));
    if (v.isUndefined()) {
        if (key == QLatin1String("saveFolder")) return tr("Pictures can only be saved in a folder in your home folder.");
        return tr("That isn’t one of the choices.");
    }
    if (key == QLatin1String("saveFolder") && QFileInfo(expand(v.toString())).exists() && !QFileInfo(expand(v.toString())).isDir())
        return tr("That isn’t a folder.");
    QJsonObject o = readObject(settingsPath());   // what's there now, the app's own keys included
    o.insert(key, v);
    const QString why = write(settingsPath(), o);
    if (!why.isEmpty()) return why;
    m_file = o;
    emit changed();
    return {};
}

QString ScreenshotSettings::setRule(const QString &appId, const QString &rule)
{
    QJsonObject o = readObject(rulesPath());
    if (rule == QLatin1String("forget")) o.remove(appId);
    else if (rule == QLatin1String("ask") || rule == QLatin1String("allow")) o.insert(appId, rule);
    else return tr("That isn’t one of the choices.");
    const QString why = write(rulesPath(), o);
    if (!why.isEmpty()) return why;
    load();
    emit changed();
    return {};
}

QString ScreenshotSettings::write(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return tr("Couldn’t save the setting: %1").arg(f.errorString());
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) return tr("Couldn’t save the setting: %1").arg(f.errorString());
    return {};
}

QVariantList ScreenshotSettings::folders() const
{
    QVariantList out;
    QStringList seen;
    auto add = [&](const QString &full, const QString &sub) {
        const QString t = tilde(QDir::cleanPath(full));
        if (seen.contains(t) || !t.startsWith(QLatin1String("~/"))) return;
        seen << t;
        out.append(QVariantMap{{QStringLiteral("value"), t}, {QStringLiteral("label"), words(t)}, {QStringLiteral("sub"), sub}});
    };
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    add(expand(defaults().value(QStringLiteral("saveFolder")).toString()), tr("Zirah’s own choice"));
    add(expand(settings().value(QStringLiteral("saveFolder")).toString()), QString());
    add(pictures, QString());
    for (const QFileInfo &d : QDir(pictures).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase))
        if (!d.fileName().startsWith(u'.')) add(d.filePath(), QString());
    add(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), tr("Pictures show on the desktop"));
    add(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), QString());
    add(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), QString());
    return out;
}
