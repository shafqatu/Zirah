#pragma once
// Who sent a D-Bus call, in the bus's own words: one GetConnectionCredentials
// answer, so the user and the process are those of the same connection.
//
// No answer means nobody. A caller that sent its call and left the bus at
// once can't be looked up any more, and QDBusReply<uint>::value() of such a
// lookup is 0: a failed uid read as root, a failed pid read as pid 0. Here
// the uid is then uint(-1) and the pid 0, and known() is false; check
// known() before anything else (uint(-1) passes "uid >= 1000").
#include <QDBusUnixFileDescriptor>
#include <QString>

class QDBusConnection;
class QDBusMessage;

namespace zirah
{
struct BusCaller
{
    static constexpr uint kNobody = uint(-1);
    uint uid = kNobody;
    uint pid = 0;                    // 0: unknown, never a process to look at
    QDBusUnixFileDescriptor pidfd;   // the bus's ProcessFD, when it hands one out (held while this lives)

    bool known() const { return uid != kNobody && pid != 0; }
    int fd() const { return pidfd.isValid() ? pidfd.fileDescriptor() : -1; }
    /**
     * The pid is still this caller's: the process the bus's pidfd refers to
     * hasn't ended, so its number wasn't handed to another (the pidfd's
     * fdinfo, the kernel's word). Ask it after reading /proc/<pid>: true
     * means what was read was the caller's. False when unknown, and without
     * the bus's pidfd (Zirah's bus, dbus-daemon 1.16 on Linux 6.12, always
     * hands one out); never a pidfd opened afterwards, of a pid that may be
     * someone else's by then.
     */
    bool stillThere() const;
};

// The sender of @call on @bus (unknown when it isn't a call from the bus).
// @timeoutMs: how long the bus may take to answer (unknown after that).
BusCaller busCaller(const QDBusConnection &bus, const QDBusMessage &call, int timeoutMs = 5000);
// The connection that owns @name, unique or well-known
BusCaller busCallerOf(const QDBusConnection &bus, const QString &name, int timeoutMs = 5000);
}
