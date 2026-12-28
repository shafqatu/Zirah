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
// Museum, NASA and Unsplash pictures say what they are (title, maker or
// photographer, place, year or day, owner, number, licence, url) and name the
// whole picture ("whole"); "focus" is where across a picture a screen taller
// than 16:10 looks (0 its left edge, 1 its right; the middle if not given).
// "more": the pictures on Control Panel's "More pictures" shelf, fetched from
// zirah.org into ~/.local/share/zirah/wallpapers/more (src/controlpanel/
// morepictures.h), each with its group and its files' sizes and SHA-256.
#include <QHash>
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
    /** Where across the picture a tall screen looks: a wallpaper as
     *  Theme.wallpaper has it (an id, "unix-…", or a shelf picture's file) */
    Q_INVOKABLE qreal focusOf(const QString &wallpaper) const;
    /** What the desktop shows for a theme's saved choice, as the shell
     *  decides it: the picture's id or file, the theme's own when that one
     *  isn't here (0.9.10's pictures went to the shelf), "" for the pattern */
    Q_INVOKABLE QString resolve(const QString &theme, const QString &saved) const;

  private:
    QVariantMap m_themes, m_defaults, m_styles;
    QVariantList m_groups;
    QHash<QString, qreal> m_focus;
};
