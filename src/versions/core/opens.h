#pragma once
// Is this open() going to change the file? The kernel says only that a file
// is being opened, not how, while the program waits for the answer: its own
// system call says the rest (/proc/<thread>/syscall: the call's number, then
// its arguments).
#include <sys/types.h>

namespace versions
{
enum class Intent {
    Read,
    Append,    // only adds to the end
    Write,
    Unknown,   // can't tell: treated as a write (one copy too many, never one too few)
};

/** What the waiting thread is about to do with the file it's opening. */
Intent intentOf(pid_t thread);
/**
 * The same through `syscall`, that thread's /proc/<thread>/syscall kept open
 * (read again from its start each time). False if it can't be read any more:
 * the thread has ended (a new one with its number is another file).
 */
bool intentAt(int syscall, pid_t thread, Intent *intent);

/**
 * The same from the line /proc gives. `how` reads the 8 bytes of openat2's
 * flags at an address in the program's memory (false: it couldn't).
 */
Intent intentFrom(const char *line, bool (*how)(void *where, unsigned long address, unsigned long long *flags), void *where);
}
