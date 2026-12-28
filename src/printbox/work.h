#pragma once
// The printer box's work, one job at a time, run as root by its service
// (service.cpp starts `zirah-printbox work …` as a child, in its own cgroup,
// and passes each line on as the Progress signal) or by the daily timer.
//
// Each job prints one JSON object per line as it goes,
//   {"stage": KEY, "progress": 0..1 (or -1: not known), "bytes": N, "total": N}
// and ends with {"done": true, …} (exit 0) or {"error": CODE, "detail": "…"}
// (exit 1). Words are the windows' (they know the person's language); the
// codes and stages are listed in work.cpp.
#include <QString>
#include <QStringList>

namespace printbox
{
/** A maker's driver (FILE: the service's private copy) into the box, made the first time */
int workInstall(const QString &file, const QString &shownName);
/** A printer into the box with one of its drivers, and its queue into Zirah's CUPS */
int workAdd(const QString &uri, const QString &address, const QString &ppd, const QString &title, const QString &location);
/** One printer out of the box (and Zirah's queue for it) */
int workRemovePrinter(const QString &queue);
/** A driver out of the box, with the printers that use it */
int workRemoveDriver(const QString &package);
/** The whole box, its drivers and printers */
int workRemoveBox();
/** Debian's security updates into the box (daily; waits on metered networks unless anyway) */
int workUpdate(bool anyway);
/** Before the box starts (its unit's ExecStartPre, root) and whenever Zirah's firewall loads
 *  again: the queue door's folder, and the box's walls on the network (the firewall's table
 *  zirah_printbox, with the printers it may reach). Fails when the walls can't be made */
int walls();
/** Before the box starts (its unit's ExecStartPre, root): when nothing of the box's account
 *  runs, Podman's own records of it as a restart of the computer leaves them (podman system
 *  migrate), so a box systemd stopped behind Podman's back starts again */
int tidy();
/** Can it take this driver here? The facts as JSON, as the box's service reads them (for
 *  checks by hand and tests; the Installer reads them itself, src/common/packageinfo.cpp) */
int workLook(const QString &file);
}
