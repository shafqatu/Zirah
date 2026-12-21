#pragma once
// What the person said about each app, and what it last saw.
//
//   ~/.config/zirah/screen-apps.json          {"<app key>": "ask" | "allow"}
//       the "Next time" choice; Control Panel's "Apps that can see your
//       screen" lists and edits it. An app gets a line the first time it's
//       allowed to see the screen.
//   ~/.local/state/zirah/screen-apps-history.json
//       {"<app key>": {"name", "icon", "what": "window"|"screen"|"screenshot",
//                      "when": unix seconds, "exe", "last": {kind, output, appId, title}}}
//       what each app last saw (Control Panel's "Shared a window today at
//       14:30"), and the program that asked, so "Always allow" holds only
//       for that program.
#include <QJsonObject>
#include <QString>

namespace portal
{
class Rules
{
  public:
    /** "allow" or "ask" (also for apps not listed). */
    static QString rule(const QString &key);
    static void setRule(const QString &key, const QString &rule);
    static QJsonObject history(const QString &key);
    /** Notes what an app saw now; last is the share's target ({} for screenshots). */
    static void remember(const QString &key, const QString &name, const QString &icon, const QString &exe,
                         const QString &what, const QJsonObject &last);
    static QString rulesPath();
    static QString historyPath();
};
}
