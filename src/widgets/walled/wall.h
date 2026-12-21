#pragma once
// zirah-widget-walled's walls (src/widgets/CONTRACT.md): Landlock, limits
// and a seccomp filter, as Zirah Reader's PDF renderer seals itself
// (src/reader/render/sandbox.cpp), for three kinds of walled program:
//
//   Widget   a person's widget on the desktop. Reads /usr, /etc, fonts, its
//            own folder; writes nothing; no programs, no processes; online
//            (only with an agreed host): TCP to port 443 only, else no network.
//   Preview  the same, offline, and it may write its pictures in one folder.
//   Script   a bar script: reads /usr, /etc and its own folder, runs programs
//            from /usr and that folder; no network, no sockets, writes nothing.
//
// Landlock comes first, at the very start of main while there is one thread
// (it holds for the thread that asks and those it starts later); the rest
// comes once Qt has connected to the compositor and loaded what it needs
// (seal(): every thread at once).
#include <QByteArray>

namespace wall
{
enum class Kind { Widget, Preview, Script };

struct Places
{
    QByteArray widgetDir;   // Widget, Preview: the widget's folder (read)
    QByteArray outDir;      // Preview: where its pictures go (read and write)
    QByteArray scriptDir;   // Script: the script's folder (read and run)
};

// Not dumpable, and SIGPIPE/SIGXFSZ ignored: first thing in main
void early();
// No new privileges, then Landlock; true also on a kernel without Landlock
// (AppArmor and seccomp still hold). Only while single-threaded.
bool landlock(Kind kind, bool online, const Places &places);
// Limits, not dumpable, seccomp on every thread
bool seal(Kind kind, bool online);
int landlockAbi();
// --check-wall: tries what each wall must refuse and what must still work
int check();
}
