#include "lockscreen.h"
#include "trust.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <unistd.h>

namespace {
QByteArray readSmall(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(64).trimmed() : QByteArray();
}
}   // namespace

// A zirah-lock the kernel vouches for (setgid zirah-lock, this person's,
// trust.hpp; one started against someone else's compositor gives the group
// up) in this very login session (its audit session id: swayidle starts it,
// for the idle time, Super+L, the Lock button and before sleep, and swayidle
// comes with the session, wayfire.ini, or again from the shell).
// Until 0.9.10 a name was enough: a process merely called zirah-lock held
// every USB card back until it ended and made the cards say the screen was
// locked, told Lend the screen had locked, and kept Workflows' shortcuts,
// typing, clipboard history and Weather's fetches off. swaylock isn't
// Zirah's lock screen any more (mkosi.conf). The security service checks the
// same itself before it lets the only keyboard in (src/securityd/service.cpp,
// lockedInFront).
bool zirahLockScreenUp()
{
    const QByteArray session = readSmall(QStringLiteral("/proc/self/sessionid"));
    if (session.isEmpty()) return false;
    const QDir proc(QStringLiteral("/proc"));
    const uint me = ::getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        if (readSmall(proc.filePath(pid) + QStringLiteral("/comm")) != "zirah-lock") continue;
        if (readSmall(proc.filePath(pid) + QStringLiteral("/sessionid")) != session) continue;
        if (zirah_trust::is_protected(pid_t(pid.toInt()), -1, zirah_trust::protected_program::lock, uid_t(me))) return true;
    }
    return false;
}
