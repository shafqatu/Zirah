#pragma once
// What zirah-box-doors (boxdoors.cpp) asks the kernel about boxes and the
// connections it passes on, as plain functions: a connection inside a box's
// own network namespace (for a return port: the person's browser comes in on
// localhost here and reaches the app waiting in the box), whether the box is
// still listening, and who is at the other end of a connection.
//
// Like nsbind.h, joining a box's namespaces happens in a forked child (a
// program with threads can't), through Podman's own user namespace (its
// conmon's), which belongs to the person.
#include <QHostAddress>
#include <QString>

#include <sys/types.h>

namespace lockers::doors
{
/** A connection being made inside a box, by a forked child: fd becomes
 *  readable once the child is done (finishDial), and never blocks the service. */
struct Dial
{
    int fd = -1;
    pid_t child = 0;
};
/** Starts connecting to address:port inside the box whose first process is
 *  boxPid (boxPidFd its pidfd: that it is still that process; -1: not known), its network namespace,
 *  joined through Podman's user namespace (conmonPid's). false: it couldn't start. */
bool startDial(pid_t conmonPid, pid_t boxPid, int boxPidFd, const QHostAddress &address, quint16 port, Dial *out);
/** Once dial.fd is readable: the connected socket, or -1 with *error (an errno,
 *  or -1 when the namespaces couldn't be joined). Reaps the child, closes dial.fd. */
int finishDial(Dial &dial, int *error);
/** Gives up on it: the child is killed and reaped, dial.fd closed. */
void abortDial(Dial &dial);

/** Whether something in the box listens on port on its loopback or every
 *  address (its own /proc/PID/net/tcp and tcp6); *known false when those couldn't be read. */
bool listensInBox(pid_t boxPid, quint16 port, bool *known);

/**
 * The connection from peer:peerPort to our localPort is from one of the
 * person's own programs here: the kernel's table says it's the person's
 * account's (not another account's on this computer), and it isn't one of
 * the boxes' network helpers (pasta, slirp4netns) passing a box's traffic
 * to this computer's localhost. A socket no readable program of the
 * person's holds is refused too: then whose it is can't be told. *why says
 * which, when not.
 */
bool ownPeer(const QHostAddress &peer, quint16 peerPort, const QHostAddress &local, quint16 localPort, QString *why);

/** Something listens on port on this computer, at any of its addresses (/proc/net/tcp and tcp6). */
bool listensHere(quint16 port);

/**
 * pid is a process of the box whose first process is boxPid: it is in that
 * box's own mount and PID namespaces. (An app the box runs with podman exec
 * comes from a conmon of its own, so its parents say nothing.)
 */
bool sameBox(pid_t pid, pid_t boxPid);

/** A process's own name (/proc/PID/comm), as plain text of at most 32 letters ("" if gone). */
QString processName(pid_t pid);
/** The app a link came from: the peer, or (when that is the box's xdg-open,
    a shell or env) the program above it in the same box, three steps up at most. */
QString appName(pid_t pid, pid_t boxPid);

/** The process at the other end of a Unix socket (SO_PEERCRED), 0 if unknown. */
pid_t peerPid(int fd);
}
