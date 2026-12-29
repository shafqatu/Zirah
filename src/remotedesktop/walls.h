#pragma once
// zirah-remote-desktop's walls. It reads what a stranger's computer sends
// (TLS, RDP, typed keys) before anyone here has said yes, so it's built to be
// broken into without harm: one process a connection, no files of the
// person's, no new programs, no new connections, nothing written.
//
//   1. early()      at the very start: no SIGPIPE, no SIGXFSZ
//      hide()       not dumpable, once it has connected to the screen (the
//                   compositor's gate looks at /proc/<pid>/exe and who
//                   started it when it connects, src/capture/gate.cpp, which
//                   a program that isn't dumpable doesn't let it)
//   2. landlock()   before any thread: read-only /usr, fonts, the graphics
//                   chip's own files; no TCP bind or connect; signals and
//                   abstract sockets only within itself
//   3. (the screen, Qt, the H.264 maker and FreeRDP start, inside Landlock)
//   4. seal()       limits and seccomp, for every thread: no exec, no fork,
//                   no new sockets, no file opened for writing, no memory
//                   made executable, signals to itself only
// --check-sandbox tries each.
#include <QByteArray>
#include <QString>
#include <functional>
#include <utility>
#include <vector>

namespace zrd::walls
{
void early();
void hide();
bool landlock();
bool seal();
int landlockAbi();
QByteArray statusLine(const char *key);

// --check-sandbox: refuses what it should, and still does what it must
using Works = std::vector<std::pair<QString, std::function<bool()>>>;
int check(const Works &works);
}
