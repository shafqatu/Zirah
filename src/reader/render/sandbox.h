#pragma once
// The safe reader seals itself after Qt, fontconfig and Poppler have started
// (main.cpp's warm-up) and before it reads a byte of anyone's PDF:
//
//   - not dumpable, and no new privileges (PR_SET_DUMPABLE 0, PR_SET_NO_NEW_PRIVS)
//   - limits: memory (RLIMIT_DATA, from --data-mb), no file writing
//     (RLIMIT_FSIZE 0), no core files, few open files (RLIMIT_NOFILE)
//   - Landlock, where the kernel has it: files can only be read, and only
//     under /usr, the font folders and caches, and its own /proc entry; no
//     signals to other processes, no abstract sockets
//   - a seccomp filter (written out here, for aarch64 and x86_64; any other
//     architecture's calls kill it): no running programs, no new processes or
//     sockets, no debugging others, no namespaces, mounts, keys, BPF,
//     io_uring or kernel modules, no opening files for writing, no making
//     memory executable
//
// AppArmor's zirah-pdf-render profile (mkosi.extra/etc/apparmor.d/
// zirah.pdf-render) says the same from outside.
#include <QtGlobal>

namespace sandbox
{
/** First thing in main(): not dumpable; a too-big write fails instead of killing. */
void early();
/** Seal. False (and why on stderr) if any part that must work didn't. */
bool seal(qint64 dataMB);
/** --check-sandbox: seal, then try what a taken-over reader would, and say what was refused. */
int check(qint64 dataMB);
/** Landlock's ABI version in use after seal(), 0 when the kernel has none */
int landlockAbi();
}
