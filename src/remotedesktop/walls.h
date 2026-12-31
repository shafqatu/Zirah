#pragma once
// zirah-remote-desktop's walls. It reads what another computer sends (keys,
// the pointer, what the picture should do), so it's built to be broken into
// without harm: one process a connection, no files of the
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
//   3. (the screen, Qt and the H.264 maker start, inside Landlock)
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
// Whose walls: the screen's program, the sound helper (zirah-remote-sound,
// soundhelper.cpp: PipeWire's socket, opened before seal(), and nothing else
// of the screen's: no graphics chip, no fonts), or the file keeper
// (zirah-remote-files, fileshelper.cpp: files made, written, renamed and
// removed in the one folder the shell opened for it, nothing read; without
// Landlock in the kernel it doesn't run at all)
enum class For { Screen, Sound, Files };
void name(const char *program);   // for its messages ("zirah-remote-desktop")
void early();
void hide();
// `folder`: For::Files, the folder's descriptor
bool landlock(For who = For::Screen, int folder = -1);
bool seal(For who = For::Screen);
int landlockAbi();
QByteArray statusLine(const char *key);

// --check-sandbox: refuses what it should, and still does what it must
using Works = std::vector<std::pair<QString, std::function<bool()>>>;
int check(const Works &works);
}
