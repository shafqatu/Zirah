#include "settings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
ShotSettings *s_instance = nullptr;

bool isHexColour(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    return re.match(s).hasMatch();
}
}

ShotSettings::ShotSettings(const QString &path, QObject *parent) : QObject(parent)
{
    if (!s_instance) s_instance = this;
    m_path = path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/screenshot.json"
                            : path;
    // Control Panel replaces the file when it saves, so the folder is watched
    // too, and reads are batched.
    m_reload.setSingleShot(true);
    m_reload.setInterval(150);
    connect(&m_reload, &QTimer::timeout, this, [this] {
        if (QDateTime::currentMSecsSinceEpoch() - m_ownWrite > 400) reload();
        watch();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_reload, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reload, qOverload<>(&QTimer::start));
    reload();
    watch();
}

ShotSettings *ShotSettings::instance() { return s_instance; }

ShotSettings *ShotSettings::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) s_instance = new ShotSettings(QString());
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void ShotSettings::watch()
{
    const QString dir = QFileInfo(m_path).path();
    if (!QFileInfo::exists(dir)) return;      // made on the first save
    if (!m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    if (QFile::exists(m_path) && !m_watcher.files().contains(m_path)) m_watcher.addPath(m_path);
}

void ShotSettings::reload()
{
    QFile f(m_path);
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(256 * 1024)).object();
    apply(o);
}

void ShotSettings::apply(const QJsonObject &o)
{
    // Anything missing or out of range falls back to the default, so a
    // hand-edited file can't leave the app in a state it can't show.
    const QString folder = o.value("saveFolder").toString().trimmed();
    const QString format = o.value("format").toString();
    const int timer = o.value("timer").toInt(0);
    const QString recFormat = o.value("recordFormat").toString();
    const int fps = o.value("fps").toInt(30);
    QStringList recent;
    for (const QJsonValue &v : o.value("recentColours").toArray())
        if (isHexColour(v.toString()) && !recent.contains(v.toString().toUpper()) && recent.size() < 12)
            recent << v.toString().toUpper();

    m_saveFolder = folder.isEmpty() ? standardFolder(QStringLiteral("screenshots")) : folder;
    m_format = QStringList{"png", "jpeg", "webp"}.contains(format) ? format : QStringLiteral("png");
    m_copyToo = o.value("copyToo").toBool(true);
    m_thumbnail = o.value("thumbnail").toBool(true);
    m_shutterSound = o.value("shutterSound").toBool(false);
    m_pointer = o.value("pointer").toBool(false);
    m_windowShadow = o.value("windowShadow").toBool(true);
    m_timer = QList<int>{0, 3, 5, 10}.contains(timer) ? timer : 0;
    m_recordFormat = recFormat == QLatin1String("webm") ? recFormat : QStringLiteral("mp4");
    m_fps = fps == 60 ? 60 : 30;
    m_showClicks = o.value("showClicks").toBool(true);
    m_microphone = o.value("microphone").toBool(true);
    m_appSound = o.value("appSound").toBool(true);
    m_recent = recent;
    emit changed();
}

bool ShotSettings::set(const QString &key, const QVariant &value)
{
    QJsonValue v;
    if (key == QLatin1String("saveFolder")) {
        const QString s = value.toString().trimmed();
        if (s.isEmpty() || s.contains(QChar(0))) return false;
        v = s;
    } else if (key == QLatin1String("format")) {
        if (!QStringList{"png", "jpeg", "webp"}.contains(value.toString())) return false;
        v = value.toString();
    } else if (key == QLatin1String("recordFormat")) {
        if (!QStringList{"mp4", "webm"}.contains(value.toString())) return false;
        v = value.toString();
    } else if (key == QLatin1String("timer")) {
        if (!QList<int>{0, 3, 5, 10}.contains(value.toInt())) return false;
        v = value.toInt();
    } else if (key == QLatin1String("fps")) {
        if (value.toInt() != 30 && value.toInt() != 60) return false;
        v = value.toInt();
    } else if (QStringList{"copyToo", "thumbnail", "shutterSound", "pointer", "windowShadow", "showClicks", "microphone", "appSound"}
                   .contains(key)) {
        v = value.toBool();
    } else if (key == QLatin1String("recentColours")) {
        QJsonArray a;
        for (const QString &c : value.toStringList())
            if (isHexColour(c) && a.size() < 12) a.append(c.toUpper());
        v = a;
    } else {
        return false;
    }

    // Merge into what's on disk, so keys Control Panel added survive
    QFile f(m_path);
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(256 * 1024)).object();
    f.close();
    o.insert(key, v);
    apply(o);
    QDir().mkpath(QFileInfo(m_path).path());
    QSaveFile out(m_path);
    if (!out.open(QIODevice::WriteOnly)) return false;
    out.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    m_ownWrite = QDateTime::currentMSecsSinceEpoch();
    const bool ok = out.commit();
    watch();
    return ok;
}

void ShotSettings::addRecentColour(const QString &hex)
{
    if (!isHexColour(hex)) return;
    QStringList list = m_recent;
    list.removeAll(hex.toUpper());
    list.prepend(hex.toUpper());
    while (list.size() > 12) list.removeLast();
    if (list != m_recent) set(QStringLiteral("recentColours"), list);
}

QString ShotSettings::expandFolder(const QString &stored)
{
    QString s = stored.trimmed();
    const QString home = QDir::homePath();
    if (s == QLatin1String("~")) return home;
    if (s.startsWith(QLatin1String("~/"))) s = home + s.mid(1);
    else if (!s.startsWith('/')) s = home + '/' + s;
    return QDir::cleanPath(s);
}

QString ShotSettings::saveFolderPath() const { return expandFolder(m_saveFolder); }

QString ShotSettings::standardFolder(const QString &which)
{
    // By their names in the person's language (~/Bilder in Swedish), as stored: "~/Bilder/Screenshots"
    const auto at = [](QStandardPaths::StandardLocation l, const char *english) {
        const QString home = QDir::homePath(), p = QStandardPaths::writableLocation(l);
        return p.startsWith(home + u'/') ? u'~' + p.mid(home.size()) : QStringLiteral("~/") + QLatin1String(english);
    };
    if (which == QLatin1String("desktop")) return at(QStandardPaths::DesktopLocation, "Desktop");
    if (which == QLatin1String("documents")) return at(QStandardPaths::DocumentsLocation, "Documents");
    return at(QStandardPaths::PicturesLocation, "Pictures") + QStringLiteral("/Screenshots");
}

QString ShotSettings::folderLabel(const QString &path)
{
    const QString home = QDir::homePath();
    const QString p = QDir::cleanPath(path);
    if (p == home) return QObject::tr("Home");
    if (p.startsWith(home + '/')) return p.mid(home.size() + 1).split('/', Qt::SkipEmptyParts).join(QStringLiteral(" › "));
    return p;
}

QString ShotSettings::saveFolderLabel() const { return folderLabel(saveFolderPath()); }
