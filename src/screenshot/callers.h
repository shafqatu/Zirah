#pragma once
// Who asks Screenshot for a picture taken at once (Window, Screen: no bar, so
// nobody chooses anything), and whether it may have one without the person
// saying yes first.
//
// Only the shell may: it calls on the person's own keys (Print Screen and
// the others, which it handles itself, src/shell/sessionsettings.cpp). It is
// recognised the way the compositor's gate recognises programs: the caller
// owns org.zirah.Shell, runs /usr/bin/zirah-shell (the same inode), and
// shows none of distrust()'s signs (src/capture/trust.hpp). Anything else,
// `zirah-screenshot --screen` from a terminal or an app included, gets
// Zirah's card: "Terminal wants a picture of your screen".
//
// The capture bar needs no check: there the person picks and takes the
// picture themselves.
#include <QDBusMessage>
#include <QVariantMap>

namespace callers
{
/** The caller is the desktop's shell. */
bool isShell(const QDBusMessage &call);

/**
 * For the card: {name, icon, appId, program, pid} of the app behind a
 * process. When that process is `zirah-screenshot` passing on its command
 * line, it is the program that ran it.
 */
QVariantMap describe(int pid);
/** The same for a D-Bus caller. */
QVariantMap describeCaller(const QDBusMessage &call);
}
