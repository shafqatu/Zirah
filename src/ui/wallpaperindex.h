#pragma once
// Zirah's own wallpapers for each theme, and what each theme shows until the
// person chooses: /usr/share/zirah/wallpapers/index.json, installed with the
// pictures (branding/wallpapers/index.json). Read once.
//   { "defaults": { "Frosted": "lake", ... },
//     "themes": { "Frosted": [ { "id": "lake", "name": "Lake" }, ... ], ... } }
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class WallpaperIndex : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap themes READ themes CONSTANT)
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
  public:
    explicit WallpaperIndex(QObject *parent = nullptr);
    QVariantMap themes() const { return m_themes; }
    QVariantMap defaults() const { return m_defaults; }
    static QString path();

  private:
    QVariantMap m_themes, m_defaults;
};
