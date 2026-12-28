#include "wallpaperindex.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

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
    const auto focus = [this](const QJsonArray &pictures) {
        for (const QJsonValue &v : pictures) {
            const QJsonObject p = v.toObject();
            const double f = p.value("focus").toDouble(0.5);
            if (f >= 0 && f <= 1 && f != 0.5) m_focus.insert(p.value("id").toString(), f);
        }
    };
    for (const QJsonValue &g : o.value("groups").toArray()) focus(g.toObject().value("pictures").toArray());
    focus(o.value("more").toArray());
}

qreal WallpaperIndex::focusOf(const QString &wallpaper) const
{
    if (m_focus.isEmpty()) return 0.5;
    QString id = wallpaper;
    if (id.startsWith(u'/')) {
        // Only the shelf's own files, not a picture of the person's that has a name like one
        static const QString shelf = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/wallpapers/more/");
        if (!id.startsWith(shelf) || !id.endsWith(QLatin1String(".webp"))) return 0.5;
        id = id.mid(shelf.size()).chopped(5);
    }
    for (const auto &style : {QLatin1String("unix-"), QLatin1String("gray-"), QLatin1String("mono-")})
        if (id.startsWith(style)) id = id.mid(5);
    return m_focus.value(id, 0.5);
}

QString WallpaperIndex::resolve(const QString &theme, const QString &saved) const
{
    if (saved == QLatin1String("pattern")) return {};
    const auto installed = [](const QString &id) {
        return !id.isEmpty() && !id.contains(u'/') && QFileInfo::exists(QStringLiteral("/usr/share/zirah/wallpapers/") + id + QStringLiteral(".webp"));
    };
    const QString d = m_defaults.value(theme).toString();
    if (saved.startsWith(u'/')) return QFileInfo(saved).isReadable() ? saved : (installed(d) ? d : QString());
    if (installed(saved)) return saved;
    return installed(d) ? d : QString();
}
