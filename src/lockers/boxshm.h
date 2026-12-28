#pragma once
// A Linux box's /dev/shm (Lockers, 0.9.11). Podman gives every container
// 64 MB of it, which is too little for a desktop app: Chromium and Electron
// put each font they use there (their font data service), and VS Code 1.151
// filled all 64 MB while it started, then stopped on its own check
// ("font_data_service_impl.cc: No space left on device", SIGTRAP, "window
// terminated unexpectedly, code 133"; 28 Dec 2026).
//
// A box gets what Zirah's own /dev/shm has: half of this computer's memory,
// as a limit (a tmpfs uses memory only for what's in it), the same as the
// walls of "Open it just this once" give. Podman can set it only when a box
// is made; a box made before 0.9.11 gets it each time it starts, from
// zirah-box (docs/design.md "Lockers", "A box's /dev/shm").
#include <QString>

#include <unistd.h>

namespace lockers
{
/** podman create's --shm-size for a new box: half of this computer's memory,
    in whole MiB. Joined to its value, so a box put back to an earlier day
    (copy/putback.cpp) gets it again from its own podman command. */
inline QString shmSizeArg()
{
    const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGESIZE);
    const qint64 mib = pages > 0 && page > 0 ? qint64(pages) * page / 2 / (1024 * 1024) : 0;
    return mib > 0 ? QStringLiteral("--shm-size=%1m").arg(mib) : QStringLiteral("--shm-size=1g");
}
}   // namespace lockers
