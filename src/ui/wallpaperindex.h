#pragma once
// Zirah's own wallpapers for each theme, and what each theme shows until the
// person chooses: /usr/share/zirah/wallpapers/index.json, installed with the
// pictures (branding/wallpapers/index.json). Read once.
//   { "defaults": { "Frosted": "lake", ... },
//     "themes": { "Frosted": [ { "id": "lake", "name": "Lake" }, ... ], ... },
//     "styles": { "Mono": "mono", ... },
//     "groups": [ { "id": "modern", "name": "Modern", "pictures": [ { "id": "dusk", ... } ] }, ... ] }
// The groups (Modern, Classic, Technology) are for every theme; a theme with a
// style of its own shows each picture redrawn in its colours, "<style>-<id>".
// Museum and NASA pictures say what they are (title, maker, year or day,
// owner, number, licence, url) and name the whole work ("whole").
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class WallpaperIndex : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap themes READ themes CONSTANT)
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
    Q_PROPERTY(QVariantMap styles READ styles CONSTANT)
    Q_PROPERTY(QVariantList groups READ groups CONSTANT)
  public:
    explicit WallpaperIndex(QObject *parent = nullptr);
    QVariantMap themes() const { return m_themes; }
    QVariantMap defaults() const { return m_defaults; }
    QVariantMap styles() const { return m_styles; }
    QVariantList groups() const { return m_groups; }
    static QString path();

  private:
    QVariantMap m_themes, m_defaults, m_styles;
    QVariantList m_groups;
};
