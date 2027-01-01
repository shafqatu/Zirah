#pragma once
// Is the sender of a D-Bus call Zirah's kernel-protected shell or lock
// screen, run by the sender's own user? (src/capture/trust.hpp, "Kernel-
// protected desktop programs".) Asks the bus for the sender's credentials
// (buscaller.h), with its pidfd when the bus hands one out (ProcessFD), so a
// pid reused in between doesn't pass. A caller the bus can't name is never
// either. Build with src/capture/trust.cpp and src/common/buscaller.cpp.
#include "../capture/trust.hpp"
#include "buscaller.h"

class QDBusConnection;
class QDBusMessage;

namespace zirah
{
bool callerIsProtected(const QDBusConnection &bus, const QDBusMessage &call, zirah_trust::protected_program program);
// The same for a caller already looked up (one answer for all its checks)
bool callerIsProtected(const BusCaller &caller, zirah_trust::protected_program program);
}
