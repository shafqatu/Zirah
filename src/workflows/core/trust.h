#pragma once
// Whether a workflow may run, and what it can reach.
//
// A workflow made or changed in Zirah Workflows is allowed as it's saved.
// One that came from someone else, or whose file changed behind the app's
// back, opens view only until the person allows it: the app keeps a hash of
// each allowed file in ~/.local/state/zirah/workflows/allowed.json, outside
// the file, so a file can't allow itself. The runner checks it before it
// runs anything.
#include "flow.h"

#include <QString>
#include <QVariantList>

namespace wf
{
QByteArray fileHash(const QByteArray &bytes);
bool isAllowed(const QString &id);                  // its file, as it is now, was allowed
bool allow(const QString &id, QString *error = nullptr);   // allow the file as it is now
void forget(const QString &id);

// Save and allow in one: what the app does on every change the person makes
bool saveAllowed(const Flow &flow, QString *error = nullptr);

// What a workflow can reach, worked out from its boxes, for the view-only page:
// [{kind: reads|writes|sends|runs|changes, text, tone: ok|warn|bad}]
QVariantList reachOf(const Flow &flow);
bool hasCommands(const Flow &flow);
// Take out every Run a command box, joining what went into it to what came out
Flow withoutCommands(const Flow &flow);

// Bring a workflow file in (opened from Files, or arrived by Nearby Share): a
// copy under a new id in the library, view only. Its id, or "" with *error.
QString importFlow(const QString &path, const QString &via, QString *error = nullptr);
}
