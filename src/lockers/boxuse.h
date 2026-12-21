#pragma once
// What runs inside a Linux box (Lockers), and whether any of it is the
// person's: for "Stop when I'm not using it" (boxidle.cpp) and the apps
// boxes' daily update (appsbox.cpp). Read from the kernel's own files (the
// box's control group and /proc), so looking costs nothing and doesn't wake
// Podman. 12 December 2026.
//
// Everything in a box counts as the person's, with or without a window,
// except:
//   - what keeps the box alive (podman-init and its "sleep infinity");
//   - helpers that other programs start and leave behind: the box's X server
//     (zirah-box-x11), D-Bus and what it starts, GnuPG's agent (kHelpers);
//   - a shell whose terminal window has closed. Podman leaves such a shell
//     running where nobody can reach it; zirah-box notes the window's
//     program in ZIRAH_BOX_CLIENT, and when that is gone the shell doesn't
//     count. What it runs does, so a server started there keeps its box on.
// A program this doesn't know counts: better a box that stays on than a
// server that ends.
#include <QList>
#include <QString>
#include <QStringList>

namespace lockers
{
struct BoxProgram
{
    int pid = 0, parent = 0, session = 0;
    quint64 started = 0;    // clock ticks after the computer's start
    char state = 'S';
    bool terminal = false;  // has a terminal
    QString comm;           // the kernel's name for it, at most 15 characters
    QStringList args;
    bool windowGone = false;   // leads a terminal session whose window has closed
};

struct BoxUse
{
    bool running = false;
    int terminals = 0;        // shells in an open terminal window
    QStringList programs;     // the person's other programs, by name, each once
    quint64 cpu = 0;          // µs of processor time the box has used
    bool any() const { return terminals > 0 || !programs.isEmpty(); }
};

// Sorts a box's programs into the person's and the box's own (cpu isn't set)
BoxUse judge(const QList<BoxProgram> &programs);

// Running containers: their IDs. Looks in the person's own part of the
// control groups, where rootless Podman keeps them.
QStringList runningContainers();
BoxUse boxUse(const QString &containerId);
// Every program in a running box, and whether one by the kernel's name for it
// is a helper (kHelpers): for a command that waits for what it started (boxcmd.cpp)
QList<int> boxPids(const QString &containerId);
bool boxHelper(const QString &comm);

// Held while a box is being stopped by itself (exclusive), or while something
// must not lose it (shared: zirah-box as it starts a program, the apps
// boxes' installs and updates). zirah-box also touches it: the box was used.
QString boxLockFile(const QString &box);
}
