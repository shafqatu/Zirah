#include "callers.h"
#include "../common/protectedcaller.h"

#include "appinfo.h"
#ifdef ZIRAH_HAVE_CAPTURE
#include "capture.h"
#include "trust.hpp"
#endif

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QFileInfo>

namespace callers
{
namespace
{
int pidOf(const QDBusMessage &call)
{
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus || call.service().isEmpty()) return 0;
    const QDBusReply<uint> pid = bus->servicePid(call.service());
    return pid.isValid() ? int(pid.value()) : 0;
}
}

bool isShell(const QDBusMessage &call)
{
#ifdef ZIRAH_HAVE_CAPTURE
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return false;
    // The shell's own connection: not a second zirah-shell started to pass a
    // request on, nor a program that became zirah-shell after connecting
    const QDBusReply<QString> owner = bus->serviceOwner(QStringLiteral("org.zirah.Shell"));
    if (!owner.isValid() || owner.value() != call.service()) return false;
    // The kernel-protected shell (src/capture/capture.h): not dumpable, so
    // known by the group it keeps, never by its file
    if (!zirah::callerIsProtected(QDBusConnection::sessionBus(), call, zirah_trust::protected_program::shell)) {
        qWarning("zirah-screenshot: not trusting the shell (pid %d): it isn't the protected shell", pidOf(call));
        return false;
    }
    return true;
#else
    Q_UNUSED(call)
    return false;
#endif
}

QVariantMap describe(int pid)
{
    int who = pid;
    QString program;
#ifdef ZIRAH_HAVE_CAPTURE
    // `zirah-screenshot --screen` passing its command line on: the one that ran it
    if (ZirahCapture::isCaptureProgram(pid, QStringLiteral(SCREENSHOT_EXE))) {
        const int parent = int(zirah_trust::parent_of(pid));
        if (parent > 1) who = parent;
    }
    program = QString::fromStdString(zirah_trust::exe_of(who));
    if (program.isEmpty()) program = QString::fromStdString(zirah_trust::comm_of(who));
#endif
    // Its app, from the unit Zirah's launcher started it in, else the app
    // whose program it is, else the nearest one up the line that is an app
    // (zsh in a Terminal started by a shortcut is Terminal). Not past the
    // desktop itself: everything was started by it in the end.
    portal::AppInfo app = portal::identifyProcess(who);
#ifdef ZIRAH_HAVE_CAPTURE
    for (int up = who, steps = 0; app.id.isEmpty() && steps < 8; ++steps) {
        up = int(zirah_trust::parent_of(up));
        const std::string above = zirah_trust::exe_of(up);
        if (up <= 1 || above.empty() || above == SHELL_EXE || above == "/usr/bin/wayfire"
            || above.rfind("/usr/lib/systemd/", 0) == 0 || above.rfind("/usr/sbin/", 0) == 0)
            break;
        const portal::AppInfo candidate = portal::identifyProcess(up);
        if (!candidate.id.isEmpty()) app = candidate;
    }
#endif
    QString name = app.name;
    if (name.isEmpty()) name = QFileInfo(program).fileName();
    return {{QStringLiteral("name"), name}, {QStringLiteral("icon"), app.icon}, {QStringLiteral("appId"), app.id},
            {QStringLiteral("program"), program}, {QStringLiteral("pid"), who}};
}

QVariantMap describeCaller(const QDBusMessage &call)
{
    return describe(pidOf(call));
}
}
