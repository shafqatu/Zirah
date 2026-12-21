#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// A file that goes for good, not only its name: its own blocks are written
// over where they lie (random bytes, down to the disk) before it's removed.
// For services that keep copies of people's files and are asked to forget
// them (older versions, travel mode). What an SSD keeps in its spare blocks
// nobody can write to: see src/travel/CONTRACT.md.
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#include <vector>

namespace zirah
{
/** Written over and removed. False (errno says why): it couldn't be written over; it's removed all the same. */
inline bool scrubAndRemove(const char *path)
{
    bool ok = true;
    const int fd = ::open(path, O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    struct stat st = {};
    if (fd < 0) {
        ok = errno == ENOENT;
    } else if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink <= 1) {
        std::vector<char> random(1024 * 1024);
        for (off_t at = 0; ok && at < st.st_size;) {
            const size_t n = size_t(std::min<off_t>(st.st_size - at, off_t(random.size())));
            for (size_t got = 0; got < n;) {
                const ssize_t r = ::getrandom(random.data() + got, n - got, 0);
                if (r <= 0) { ok = errno == EINTR; if (!ok) break; continue; }
                got += size_t(r);
            }
            const ssize_t w = ok ? ::pwrite(fd, random.data(), n, at) : -1;
            if (w <= 0) ok = false;
            else at += w;
        }
        ok = ::fdatasync(fd) == 0 && ok;
    }
    if (fd >= 0) ::close(fd);
    return (::unlink(path) == 0 || errno == ENOENT) && ok;
}
}
