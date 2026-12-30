#include "opens.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sched.h>
#include <sys/uio.h>
#include <unistd.h>

#ifndef __O_TMPFILE
#define __O_TMPFILE 020000000
#endif

namespace versions
{
namespace
{
Intent fromFlags(unsigned long long flags)
{
    if (flags & O_TRUNC) return Intent::Write;   // emptied even when opened to read
    if ((flags & O_ACCMODE) == O_RDONLY) return Intent::Read;
    return (flags & O_APPEND) ? Intent::Append : Intent::Write;
}

bool readHow(void *where, unsigned long address, unsigned long long *flags)
{
    iovec here{flags, sizeof *flags}, there{reinterpret_cast<void *>(address), sizeof *flags};
    return process_vm_readv(*static_cast<pid_t *>(where), &here, 1, &there, 1, 0) == ssize_t(sizeof *flags);
}
}

Intent intentFrom(const char *line, bool (*how)(void *, unsigned long, unsigned long long *), void *where)
{
    char *p = nullptr;
    const long number = std::strtol(line, &p, 10);
    if (p == line || number < 0) return Intent::Unknown;
    unsigned long arg[4] = {};
    for (unsigned long &a : arg) {
        char *next = nullptr;
        a = std::strtoul(p, &next, 16);
        if (next == p) return Intent::Unknown;
        p = next;
    }
    // Numbers differ by the kind of processor, and 32-bit programs have their
    // own. None of the numbers below means another call that opens files in
    // the other set, and only a call that opens files can be waiting here.
    switch (number) {
#if defined(__x86_64__)
    case 2: return fromFlags(arg[1]);     // open
    case 257: return fromFlags(arg[2]);   // openat
    case 85: return Intent::Write;        // creat
    case 304: return fromFlags(arg[2]);   // open_by_handle_at
    case 59: case 322: return Intent::Read;   // a program being started (execve, execveat)
    case 5: return fromFlags(arg[1] & 0xffffffffUL);     // 32-bit: open
    case 295: return fromFlags(arg[2] & 0xffffffffUL);   // 32-bit: openat
    case 8: return Intent::Write;         // 32-bit: creat
    case 11: case 358: return Intent::Read;   // 32-bit: execve, execveat
#elif defined(__aarch64__)
    case 56: return fromFlags(arg[2]);    // openat
    case 265: return fromFlags(arg[2]);   // open_by_handle_at
    case 221: case 281: return Intent::Read;   // execve, execveat
    case 5: return fromFlags(arg[1] & 0xffffffffUL);     // 32-bit: open
    case 322: return fromFlags(arg[2] & 0xffffffffUL);   // 32-bit: openat
    case 8: return Intent::Write;         // 32-bit: creat
    case 11: case 387: return Intent::Read;   // 32-bit: execve, execveat
#endif
    case 437: {   // openat2: its flags are in the program's own memory
        unsigned long long flags = 0;
        return how && how(where, arg[2], &flags) ? fromFlags(flags) : Intent::Unknown;
    }
    default: return Intent::Unknown;
    }
}

bool intentAt(int syscall, pid_t thread, Intent *intent)
{
    *intent = Intent::Unknown;
    // The question can arrive a moment before the thread is asleep: "running" then
    for (int tries = 0; tries < 400; ++tries) {
        char line[256];
        const ssize_t n = ::pread(syscall, line, sizeof line - 1, 0);
        if (n <= 0) return false;
        line[n] = '\0';
        if (std::strncmp(line, "running", 7) != 0) {
            *intent = intentFrom(line, readHow, &thread);
            return true;
        }
        if (tries < 50) sched_yield();
        else usleep(10);
    }
    return true;
}

Intent intentOf(pid_t thread)
{
    char path[48];
    std::snprintf(path, sizeof path, "/proc/%d/syscall", int(thread));
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    Intent intent = Intent::Unknown;
    if (fd >= 0) {
        intentAt(fd, thread, &intent);
        ::close(fd);
    }
    return intent;
}
}
