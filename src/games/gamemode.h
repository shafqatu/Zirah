#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Feral Interactive's GameMode, as games and Steam know it
// (com.feralinteractive.GameMode at /com/feralinteractive/GameMode): a game
// that asks for game mode gets it, until it ends or lets go. Flatpak apps ask
// through the portal (xdg-desktop-portal's GameMode portal), which passes
// pidfds on; games outside a sandbox ask with their pid. Zirah's game mode is
// the shell's (src/shell/gamemode.cpp): this only says a game asked.
#include "service.h"

#include <QDBusAbstractAdaptor>
#include <QDBusUnixFileDescriptor>
#include <QFile>

#include <sys/syscall.h>
#include <unistd.h>

namespace zirah::games
{
class GameModeAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.feralinteractive.GameMode")
    Q_PROPERTY(int ClientCount READ clientCount)

  public:
    GameModeAdaptor(QObject *holder, Service *service) : QDBusAbstractAdaptor(holder), m_service(service) {}
    int clientCount() const { return m_service->clientCount(); }

  public slots:
    int RegisterGame(int pid) { return m_service->registerGame(pid, pidfdOf(pid)); }
    int UnregisterGame(int pid) { return m_service->unregisterGame(pid); }
    int QueryStatus(int pid) { return m_service->queryGame(pid); }
    int RegisterGameByPID(int, int pid) { return RegisterGame(pid); }
    int UnregisterGameByPID(int, int pid) { return UnregisterGame(pid); }
    int QueryStatusByPID(int, int pid) { return QueryStatus(pid); }
    int RegisterGameByPIDFd(const QDBusUnixFileDescriptor &, const QDBusUnixFileDescriptor &game)
    {
        const int pid = pidOf(game);
        return pid > 0 ? m_service->registerGame(pid, ::dup(game.fileDescriptor())) : -1;
    }
    int UnregisterGameByPIDFd(const QDBusUnixFileDescriptor &, const QDBusUnixFileDescriptor &game) { return m_service->unregisterGame(pidOf(game)); }
    int QueryStatusByPIDFd(const QDBusUnixFileDescriptor &, const QDBusUnixFileDescriptor &game) { return m_service->queryGame(pidOf(game)); }
    int RefreshConfig() { return 0; }

  private:
    static int pidfdOf(int pid)
    {
        return pid > 0 ? int(::syscall(SYS_pidfd_open, pid, 0)) : -1;
    }
    // A pidfd's process (its fdinfo's "Pid:" line)
    static int pidOf(const QDBusUnixFileDescriptor &fd)
    {
        if (!fd.isValid()) return -1;
        QFile info(QStringLiteral("/proc/self/fdinfo/%1").arg(fd.fileDescriptor()));
        if (!info.open(QIODevice::ReadOnly)) return -1;
        for (const QByteArray &line : info.read(4096).split('\n'))
            if (line.startsWith("Pid:")) return line.mid(4).trimmed().toInt();
        return -1;
    }

    Service *m_service;
};
} // namespace zirah::games
