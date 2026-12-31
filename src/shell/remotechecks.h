#pragma once
// Zirah Remote for work: the shell's plain checks of files (src/remote/
// CONTRACT.md "Printing and files back", "Clipboard pictures and dropped
// files"), apart so the tests check them (tests/tst_remotechecks.cpp).
//
//   - Send to: a file Files names is looked up as an ordinary path, never
//     through one of /proc's own links (/proc/self/fd/9 would be the shell's
//     own files: the shell is setgid, nothing else of the person's may read
//     them), never one on /proc, never one that's gone from its folder
//     (a memfd); and only the person's own regular file.
//   - Dropped files: the hidden part files the file keeper makes
//     (.zirah-remote-<tag>-<n>[-<i>].part, fileshelper.cpp), so a part left
//     behind by a keeper or shell that ended badly is taken away later, and
//     nothing else is.
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace zirah::remote
{
/** @path opened O_PATH as an ordinary path: links followed, /proc's own links
    ("magic" links: a process's fd/, exe, cwd, root) refused. -1 if not. */
inline int openPlainly(const char *path)
{
    open_how how{};
    how.flags = O_PATH | O_CLOEXEC;
    how.resolve = RESOLVE_NO_MAGICLINKS;
    return static_cast<int>(::syscall(SYS_openat2, AT_FDCWD, path, &how, sizeof how));
}

/** Why the file @st (on a file system of type @fsType) doesn't go to the other
    computer, or nullptr when it may: the person's (@me) own regular file, on
    no /proc, still in a folder, @most bytes at most. The words are
    SendTo's (Files says them). */
inline const char *sendWhy(const struct stat &st, unsigned long fsType, uid_t me, long long most)
{
    if (fsType == PROC_SUPER_MAGIC) return "unreadable";
    if (S_ISDIR(st.st_mode)) return "folder";
    if (!S_ISREG(st.st_mode)) return "special";
    if (st.st_nlink == 0) return "unreadable";
    if (st.st_uid != me) return "theirs";
    if (st.st_size > most) return "big";
    return nullptr;
}

/** Why the file open as @fd (openPlainly's) doesn't go, or nullptr; its stat in @st */
inline const char *sendWhy(int fd, uid_t me, long long most, struct stat *st)
{
    struct statfs fs{};
    if (fd < 0 || ::fstat(fd, st) != 0 || ::fstatfs(fd, &fs) != 0) return "unreadable";
    return sendWhy(*st, static_cast<unsigned long>(fs.f_type), me, most);
}

/** A name the file keeper gives a file while it comes: ".zirah-remote-", its
    tag (hex, 16 at most, or "x"), "-", the file's number, perhaps "-" and a
    second number, ".part" */
inline bool isPartName(const char *name)
{
    static const char kStart[] = ".zirah-remote-", kEnd[] = ".part";
    const size_t len = ::strlen(name), start = sizeof kStart - 1, end = sizeof kEnd - 1;
    if (len > 96 || len < start + end + 3 || ::strncmp(name, kStart, start) != 0 || ::strcmp(name + len - end, kEnd) != 0) return false;
    const char *p = name + start, *stop = name + len - end;
    // Its tag
    const char *tag = p;
    if (*p == 'x') {
        ++p;
    } else {
        while (p < stop && ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'))) ++p;
    }
    if (p == tag || p - tag > 16 || p >= stop || *p != '-') return false;
    // Its number, and the second if there's one
    for (int part = 0; part < 2 && p < stop; ++part) {
        if (*p != '-') return false;
        const char *digits = ++p;
        while (p < stop && *p >= '0' && *p <= '9') ++p;
        if (p == digits || p - digits > 10) return false;
    }
    return p == stop;
}

/** A part left behind: a regular file of the person's (@me), unchanged for a day by @now */
inline bool isLeftBehind(const struct stat &st, uid_t me, time_t now)
{
    return S_ISREG(st.st_mode) && st.st_uid == me && st.st_mtime + 24 * 3600 < now;
}
}
