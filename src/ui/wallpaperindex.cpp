#include "wallpaperindex.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

QString WallpaperIndex::path() { return QStringLiteral("/usr/share/zirah/wallpapers/index.json"); }

WallpaperIndex::WallpaperIndex(QObject *parent) : QObject(parent)
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.read(256 * 1024)).object();
    m_themes = o.value("themes").toObject().toVariantMap();
    m_defaults = o.value("defaults").toObject().toVariantMap();
    m_styles = o.value("styles").toObject().toVariantMap();
    m_groups = o.value("groups").toArray().toVariantList();
}
