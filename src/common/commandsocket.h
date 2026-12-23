#pragma once
// Where a sealed app (src/seal: Reader, Scan, Mail, Pictures, Camera) finds
// the shell for the top bar's menus, and what it checks before it trusts
// what's there (docs/design.md, "Every command findable" › "Sealed apps").
//
// Other apps listen on a socket of their own and check that the protected
// shell is the one asking (commandbridge.h's fromShell); a sealed app can't
// make that check: in its user namespace the shell's group shows as nobody
// and its AppArmor profile reads no other process's /proc. So it goes the
// other way: the shell listens in /run/zirah-shell, made at start-up as
// root:zirah-shell 1771 (src/shell/zirah-shell.tmpfiles). Only root and
// programs with the shell's group (the setgid shell, which keeps it as its
// saved group) can make anything there; anyone may go through it to a
// socket, and the person's socket is theirs alone (0600). The app connects
// to its person's socket there, and the shell checks the app
// (appcommands.h). Header only, POSIX only.
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace zirah::commands
{
inline constexpr const char kShellFolder[] = "/run/zirah-shell";

/** The person's shell's socket in `folder` */
inline std::string shellSocket(uid_t uid, const char *folder = kShellFolder)
{
    return std::string(folder) + "/commands-" + std::to_string(uid) + ".sock";
}

/** The app's check of the folder: a folder (not a link), sticky, nothing to
 *  make or remove in it for anyone but its owner and group, and not this
 *  person's (in a sealed app root and the shell's group show as nobody) */
inline bool shellFolderOk(const char *folder)
{
    struct stat st{};
    return ::lstat(folder, &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & S_ISVTX) && !(st.st_mode & S_IWOTH)
           && st.st_uid != ::getuid();
}

/** ... and of the socket: a socket of this person's. No other program of
 *  theirs can make one in that folder, so it is their shell's. */
inline bool shellSocketOk(const char *path)
{
    struct stat st{};
    return ::lstat(path, &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == ::getuid();
}
}
