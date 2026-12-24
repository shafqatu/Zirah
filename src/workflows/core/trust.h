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
bool isAllowed(const Flow &flow);                   // the very bytes it was loaded from were allowed (the runner)
bool allow(const QString &id, QString *error = nullptr);   // allow the file as it is now
void forget(const QString &id);

// Save and allow in one: what the app does on every change the person makes
bool saveAllowed(const Flow &flow, QString *error = nullptr);

// Send to a web address (0.9.7): the addresses a workflow may send to are the
// ones its boxes name (host, or host:port) when the person allows it, kept in
// ~/.local/state/zirah/workflows/web.json beside allowed.json, so a detail
// filled into an address can't send it somewhere else, and a shared file
// can't bring its own. zirah-workflow-web checks them.
QStringList webHostsOf(const Flow &flow);
QStringList allowedWebHosts(const QString &id);

// The web hook starter (0.9.7): each workflow with one has its own secret in
// ~/.local/state/zirah/workflows/hooks.json (never in the file). The agent
// listens on 127.0.0.1 only, and only while an allowed workflow has a hook.
constexpr quint16 kHookPort = 47811;
QString hookSecret(const QString &id, bool make = false);   // "" when it has none (and !make)
QString hookAddress(const QString &id);                     // http://127.0.0.1:47811/run/ID
void forgetHook(const QString &id);

// What a workflow can reach, worked out from its boxes, for the view-only page:
// [{kind: reads|writes|sends|runs|changes, text, tone: ok|warn|bad}]
QVariantList reachOf(const Flow &flow);
bool hasCommands(const Flow &flow);
// Take out every Run a command box, joining what went into it to what came out
Flow withoutCommands(const Flow &flow);

// Bring a workflow file in (opened from Files, or arrived by Nearby Share): a
// copy under a new id in the library, view only. Its id, or "" with *error.
QString importFlow(const QString &path, const QString &via, QString *error = nullptr);

// Share a workflow as a file (0.9.7): its folders in your Home become
// questions for whoever brings it in ("Where should the PDFs go?", with yours
// shown, not used); its web hook and the web addresses you allowed stay
// here; it arrives view only. "" or why not.
QString exportFlow(const Flow &flow, const QString &path);
Flow sharedCopy(const Flow &flow);
// The answers to a brought-in workflow's questions go into its boxes and
// starters (by question index); the questions are then gone
void answerQuestions(Flow &flow, const QVariantMap &answers);
}
