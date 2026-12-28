#pragma once
// The person's own wallpapers: pictures copied into
// ~/.local/share/zirah/wallpapers, so a wallpaper keeps working when the
// original is moved or deleted. Shared by the shell (slideshow, "Set as
// wallpaper" from Files and the desktop) and Control Panel › Wallpaper.
#include <QString>
#include <QStringList>

namespace zirah::wallpapers
{
QString collectionDir();
/** Pictures fetched from Control Panel › Wallpaper's "More pictures" shelf:
 *  collectionDir()/more, named as in the image (dusk.webp, unix-dusk.webp…);
 *  not in the collection, which is the person's own pictures. */
QString shelfDir();
/** The pictures in the collection, oldest first. */
QStringList collection();
/** Is this path one of the collection's pictures? */
bool inCollection(const QString &path);
/** Copy a picture into the collection (or find it there already);
 *  returns its path there, or "" and why not. */
QString add(const QString &path, QString *error = nullptr);
/** Move one of the collection's pictures to the Trash. */
bool remove(const QString &path);
}
