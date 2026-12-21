#pragma once
// Recent: the files opened from Files (~/.local/state/zirah/recent, newest
// first) together with what other apps note in the freedesktop.org list
// (~/.local/share/recently-used.xbel), newest first, only what's still there.
// Kept on this computer only.
#include <QString>
#include <QStringList>

namespace recent
{
QStringList files(int max = 100);
void add(const QString &path);
/** Forget them all (Files' own list, and the shared one's files) */
void clear();
}
