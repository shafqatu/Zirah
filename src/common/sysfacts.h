#pragma once
// Facts about this computer that several Ferrix apps show (Control Panel,
// Files, the shell's security panel). Read from /proc, /sys and /etc only;
// nothing here needs root.
#include <QDate>
#include <QString>

namespace ferrix
{
/** True when "/" sits on dm-crypt (directly or below LVM and the like). */
bool rootIsEncrypted();

/** 1 on, 0 off, -1 when the firmware has no Secure Boot (BIOS, some VMs). */
int secureBootState();

/** "2.0", "1.2" or "" when there is no TPM. */
QString tpmVersion();

/** PRETTY_NAME from /etc/os-release, e.g. "Ferrix 0.0.1". */
QString osPrettyName();
QString osVersion();
// beta or rc for a beta or release candidate (scripts/release.conf), else empty
QString osStage();
// The day a release was built from (FERRIX_BUILT); not valid in a development build
QDate osBuilt();

/** The first line of a small text file, trimmed, or "". */
QString readLine(const QString &path);

/** "1 core" or "6 cores": one and many are full phrases, %1 is the number. */
QString plural(qint64 n, const QString &one, const QString &many);

/** Bytes as people read them: "1.4 GB", "820 MB" (powers of 1000, like Files). */
QString humanSize(qint64 bytes);
}
