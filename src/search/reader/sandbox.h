#pragma once
// zirah-search-read seals itself after Qt's picture decoders, Poppler,
// Exiv2, TagLib and libarchive have started (extract.h's warm-up) and before
// it reads a byte of anyone's files. Copied from Zirah Audio's scanner
// (src/audio/scan/sandbox.*, copied, not shared):
//
//   - not dumpable, and no new privileges (PR_SET_DUMPABLE 0, PR_SET_NO_NEW_PRIVS)
//   - limits: memory (RLIMIT_DATA, --data-mb), no file writing
//     (RLIMIT_FSIZE 0), no core files, few open files (RLIMIT_NOFILE)
//   - Landlock, where the kernel has it: files can only be read, and only
//     under the folders it was given (--root, the person's home), /usr and
//     its own /proc entry; no signals to other processes, no abstract sockets
//   - a seccomp filter (written out here, for aarch64 and x86_64; any other
//     architecture's calls kill it): no running programs, no new processes or
//     sockets, no debugging others, no namespaces, mounts, keys, BPF,
//     io_uring or kernel modules, no opening files for writing, no making
//     memory executable
//
// It talks only through the pipes it was started with: requests come in on
// stdin, JSON lines go out on stdout.
#include <QByteArrayList>
#include <QtGlobal>

#include <functional>

namespace sandbox
{
/** First thing in main(): not dumpable; a too-big write fails instead of killing. */
void early();
/** Seal, letting it read under `roots` (and /usr). False (and why on stderr) if any part that must work didn't. */
bool seal(qint64 dataMB, const QByteArrayList &roots);
/** --check-sandbox: seal, then try what a taken-over reader would, and say what was refused.
 *  `decodesPicture` is tried after sealing: the reader must still do its work. */
int check(qint64 dataMB, const QByteArrayList &roots, const std::function<bool()> &decodesPicture);
/** Landlock's ABI version in use after seal(), 0 when the kernel has none */
int landlockAbi();
}
