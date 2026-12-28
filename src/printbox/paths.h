#pragma once
// The printer box's places and names, shared by its service (src/printbox)
// and the windows that show it (Control Panel › Printers & Scanners, the
// Installer, Zirah Scan). Header only.
//
// The printer box is one walled Debian 13 box that belongs to the computer,
// not to a person (docs/design.md, "The printer box"): a rootless Podman
// container of the system account zirah-printbox, with its own CUPS, holding
// makers' own printer and scanner drivers that the sealed system can't take.

namespace printbox
{
// The system account the box runs as (zirah-printbox.sysusers), and its home:
// Podman's storage, the box's package lists and downloads, the makers' files
inline constexpr const char *kAccount = "zirah-printbox";
inline constexpr const char *kHome = "/var/lib/zirah-printbox";
// What's in the box, for everyone to read (root writes it): box.json and
// drivers.tsv (key <TAB> ppd-name <TAB> package <TAB> make and model, the key
// made as Control Panel's keyOf makes it)
inline constexpr const char *kState = "/var/lib/zirah/printbox";
inline constexpr const char *kRecord = "/var/lib/zirah/printbox/box.json";
inline constexpr const char *kDrivers = "/var/lib/zirah/printbox/drivers.tsv";
// The box's container, and the plain Debian image it's made from
inline constexpr const char *kBox = "printbox";
inline constexpr const char *kImage = "docker.io/library/debian:13";
// The queue door: the box's CUPS listens on a socket in this folder (the
// folder is the box's, its group lp: only Zirah's own CUPS, whose backends
// run as lp, and root reach it). Zirah's CUPS sends pages there with
// kQueueUriPrefix + "<queue>"
inline constexpr const char *kDoorDir = "/run/cups/zirah-printbox";
inline constexpr const char *kDoorSocket = "/run/cups/zirah-printbox/cups.sock";
inline constexpr const char *kQueueUriPrefix = "ipp://%2Frun%2Fcups%2Fzirah-printbox%2Fcups.sock/printers/";
// The scanner door: SANE's net backend on this computer asks 127.0.0.1 (its
// port 6566, and saned's data ports 6567–6574); zirah-printbox-door answers
// only Zirah Scan's walled helper (AppArmor profile zirah-scan-helper) and
// carries the connection into the box, where saned listens on its own
// 127.0.0.1. These are SANE's device names of the box's scanners
inline constexpr const char *kScanPrefix = "net:127.0.0.1:";
inline constexpr int kScanPort = 6566, kScanDataFirst = 6567, kScanDataLast = 6574;
// The D-Bus service that changes the box (root, polkit: org.zirah.printbox.*)
inline constexpr const char *kService = "org.zirah.PrintBox";
inline constexpr const char *kPath = "/org/zirah/PrintBox";
inline constexpr const char *kInterface = "org.zirah.PrintBox1";
}
