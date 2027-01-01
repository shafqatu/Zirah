#include "protectedcaller.h"

#include <QDBusConnection>
#include <QDBusMessage>

namespace zirah
{
bool callerIsProtected(const BusCaller &caller, zirah_trust::protected_program program)
{
    // (the pidfd is held by caller until the check is done)
    return caller.known() && zirah_trust::is_protected(pid_t(caller.pid), caller.fd(), program, uid_t(caller.uid));
}

bool callerIsProtected(const QDBusConnection &bus, const QDBusMessage &call, zirah_trust::protected_program program)
{
    return callerIsProtected(busCaller(bus, call), program);
}
}
