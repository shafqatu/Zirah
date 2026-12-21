#include "look.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>

namespace zirah::passwords
{
QJsonObject Look::toJson() const
{
    return {{"theme", theme}, {"accent", accent}, {"uiFont", uiFont}, {"textSize", textSize}, {"reduceMotion", reduceMotion}};
}

Look Look::fromSettings(const QByteArray &json)
{
    static const QStringList themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    static const QStringList sizes{"Small", "Default", "Large", "Larger"};
    static const QRegularExpression hex(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    // A font family name: letters, digits, spaces, dots and dashes; nothing
    // that could end a CSS string or value.
    static const QRegularExpression family(QStringLiteral("^[\\p{L}\\p{N} ._-]{1,64}$"));
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    Look l;
    const QString theme = o.value("theme").toString();
    if (themes.contains(theme)) l.theme = theme;
    const QString accent = o.value("accent").toString();
    if (hex.match(accent).hasMatch()) l.accent = accent.toUpper();
    const QString font = o.value("uiFont").toString().trimmed();
    if (family.match(font).hasMatch()) l.uiFont = font;
    const QString size = o.value("textSize").toString();
    if (sizes.contains(size)) l.textSize = size;
    l.reduceMotion = o.value("reduceMotion").toBool(false);
    return l;
}

LookWatcher::LookWatcher(QObject *parent) : QObject(parent)
{
    m_path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/shell.json";
    // The shell replaces the file when it saves: watch the folder too, and
    // read once after a burst of changes.
    m_reload.setSingleShot(true);
    m_reload.setInterval(150);
    connect(&m_reload, &QTimer::timeout, this, [this] {
        const Look before = m_look;
        load();
        watch();
        if (!(before == m_look) && onChanged) onChanged();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_reload, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reload, qOverload<>(&QTimer::start));
    load();
    watch();
}

void LookWatcher::load()
{
    QFile f(m_path);
    QByteArray text;
    if (f.open(QIODevice::ReadOnly)) text = f.read(64 * 1024);
    m_look = Look::fromSettings(text);
}

void LookWatcher::watch()
{
    // Don't create the folder (the bridge only reads): until the shell has
    // made it, watch the one above.
    const QString dir = QFileInfo(m_path).path();
    const QString watched = QFileInfo::exists(dir) ? dir : QFileInfo(dir).path();
    if (QFileInfo::exists(watched) && !m_watcher.directories().contains(watched)) m_watcher.addPath(watched);
    if (QFileInfo::exists(m_path) && !m_watcher.files().contains(m_path)) m_watcher.addPath(m_path);
}
}
