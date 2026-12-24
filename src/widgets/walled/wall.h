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
//   Courier  zirah-widget-net (0.9.7): a widget's requests with its key. Reads
//            /usr, /etc and the name server's address; nothing of the home
//            folder; TCP to port 443 only; no programs, no new Unix sockets.
//
// Landlock comes first, at the very start of main while there is one thread
// (it holds for the thread that asks and those it starts later); the rest
// comes once Qt has connected to the compositor and loaded what it needs
// (seal(): every thread at once).
#include <QByteArray>

namespace wall
{
enum class Kind { Widget, Preview, Script, Courier };

struct Places
{
    QByteArray widgetDir;   // Widget, Preview: the widget's folder (read)
    QByteArray outDir;      // Preview: where its pictures go (read and write)
    QByteArray scriptDir;   // Script: the script's folder (read and run)
    bool online = false;    // (set by landlock(): a widget or courier that goes online reads the name server's address)
};

// Not dumpable, and SIGPIPE/SIGXFSZ ignored: first thing in main. `me` names
// the program in what it prints
void early(const char *me = "zirah-widget-walled");
// No new privileges, then Landlock; true also on a kernel without Landlock
// (AppArmor and seccomp still hold). Only while single-threaded.
bool landlock(Kind kind, bool online, const Places &places);
// Limits, not dumpable, seccomp on every thread
bool seal(Kind kind, bool online);
int landlockAbi();
// --check-wall: tries what each wall must refuse and what must still work
int check();
// zirah-widget-net --check-wall: the courier's wall only
int checkCourier();
// The C library loads its name-lookup modules the first time it looks a
// name up: once, before the seal (at most 1.5 s)
void warmNames(const QByteArray &host);
}
