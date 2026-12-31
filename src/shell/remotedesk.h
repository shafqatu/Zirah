#pragma once
// Zirah Remote for work, the shell's side (src/remote/CONTRACT.md "For
// work"): what a connection's screen program (src/remotedesktop) asks of the
// shell, beside what remotedesktop.cpp does for every connection. Only for a
// connection that's live in "see and use"; never while the screen is locked.
//
//   from the screen's program   text {"text","n"} an input method's text from the
//                                               app's computer: typed through
//                                               Fcitx into the text box that has
//                                               the focus (never a password box)
//                               ask {"what": "power"}   the lock and power menu
//                               ask {"what": "mic", "on"} the app's microphone here
//                                               (remotesound.h decides and answers)
//   to it                       typed {"n"}     text n went (keys after it go now)
//                               mac-keys {"on"} the compositor keeps the modifiers
//                                               (an app on a Mac: ⌘ as on a Mac)
//                               mic {"on", "why"} the app's microphone, now (remotesound.h)
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <functional>

namespace RemoteDesk
{
// How to answer a connection's screen program (gone already: nothing happens)
using Answer = std::function<void(const char *kind, const QJsonObject &body)>;

// The answer for connection `id`: `control` finds its line to the screen's
// program now (-1: gone), so an answer that comes late goes nowhere
Answer answerTo(const QString &id, std::function<int(const QString &)> control);

// The screen's program of connection `id` said something remotedesktop.cpp
// doesn't take itself. `using`: live, in see and use.
void fromScreen(const QString &id, bool using_, const QByteArray &kind, const QJsonObject &body, const Answer &answer);

// It's live in see and use (the line's "live" and its program's both came):
// `system` as the shell shows it ("Mac" for macOS), `pid` its program,
// `desk` what the app and the line both do (desk.rs)
void live(const QString &id, qint64 pid, const QString &system, const QStringList &desk, const Answer &answer);

// It's gone
void ended(const QString &id);
}
