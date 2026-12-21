#pragma once
// The safe book reader seals itself after MuPDF has started (BookDoc::warmUp
// lays out and draws a small built-in book) and before it reads a byte of
// anyone's book. The same walls as zirah-pdf-render's (src/reader/render/
// sandbox.h, copied and renamed):
//
//   - not dumpable, and no new privileges (PR_SET_DUMPABLE 0, PR_SET_NO_NEW_PRIVS)
//   - limits: memory (RLIMIT_DATA, from --data-mb), no file writing
//     (RLIMIT_FSIZE 0), no core files, few open files (RLIMIT_NOFILE)
//   - Landlock, where the kernel has it: files can only be read, and only
//     under /usr (MuPDF's and the image's fonts), the font settings and its
//     own /proc entry; no signals to other processes, no abstract sockets
//   - a seccomp filter (aarch64 and x86_64): no running programs, no new
//     processes or sockets, no debugging others, no namespaces, mounts, keys,
//     BPF, io_uring or kernel modules, no opening files for writing, no
//     making memory executable
//
// AppArmor's zirah-reader-book profile (mkosi.extra/etc/apparmor.d/
// zirah.reader-book) says the same from outside.
#include <QtGlobal>

class BookDoc;

namespace sandbox
{
/** First thing in main(): not dumpable; a too-big write fails instead of killing. */
void early();
/** Seal. False (and why on stderr) if any part that must work didn't. */
bool seal(qint64 dataMB);
/** --check-sandbox: seal, then try what a taken-over reader would, and say what was refused. */
int check(qint64 dataMB, BookDoc *doc);
/** Landlock's ABI version in use after seal(), 0 when the kernel has none */
int landlockAbi();
}
