#pragma once
// Helpers of the desktop's that make no sense without it (remote desktop's
// server, the screen reader): should the desktop stop
// by itself, the kernel ends them too, and the next one starts its own
// (src/shell/keeper). Not for a program installed setgid (the captions'
// listener, the picture for a TV): the kernel forgets the wish when it starts
// one, so that has to ask for itself.
#include <QProcess>

#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>

namespace zirah
{
/** Call before start(); from the program's main thread (it's that thread's end the kernel looks at). */
inline void endsWithUs(QProcess &p)
{
    p.setChildProcessModifier([us = ::getpid()] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != us) ::_exit(127);   // gone already
    });
}
}
