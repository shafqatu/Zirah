#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Travel mode's last step writes over the disk's empty space
// (src/travel/sweep). While that goes on the disk looks nearly full and isn't:
// nothing may be thrown away to make room (older versions, ways back), and
// nobody needs a warning. Ask here before doing either.
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <string_view>

namespace zirah::travel
{
/**
 * True while zirah-travel-sweep runs. Its note is touched every few seconds,
 * so one that stopped halfway isn't believed for longer than a minute.
 */
inline bool sweeping(const char *note = "/run/zirah/travel-sweep.json")
{
    const int fd = ::open(note, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat st = {};
    struct timespec now = {};
    char text[512];
    ssize_t n = -1;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) n = ::read(fd, text, sizeof text);
    ::close(fd);
    if (n <= 0 || std::string_view(text, size_t(n)).find("\"finished\":false") == std::string_view::npos) return false;
    ::clock_gettime(CLOCK_REALTIME, &now);
    return now.tv_sec - st.st_mtim.tv_sec < 60 && st.st_mtim.tv_sec - now.tv_sec < 60;
}
}
