#pragma once
// Where Downloads keeps its list: ~/.local/share/zirah/downloads/state.json,
// readable only by its owner (it can hold a site's sign-in cookies until the
// file has arrived). Finished downloads stay listed for 30 days.
#include <QByteArray>
#include <QList>
#include <QString>

struct Download;

namespace store
{
QString folder();
QString path();
QByteArray serialize(const QList<Download *> &list);
QList<Download *> load();
bool write(const QByteArray &json);
/** True when the saved list has downloads to carry on with (not paused, not finished). */
bool anyWork();
}
