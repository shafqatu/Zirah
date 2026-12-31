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
};

// The sender of @call on @bus (unknown when it isn't a call from the bus)
BusCaller busCaller(const QDBusConnection &bus, const QDBusMessage &call);
// The connection that owns @name, unique or well-known
BusCaller busCallerOf(const QDBusConnection &bus, const QString &name);
}
