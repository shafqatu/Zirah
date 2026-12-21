#pragma once
// Whether a process runs in a once-locker ("Open it just this once",
// src/once/CONTRACT.md), and in which: everything of one runs in the systemd
// user service app-zirah-once-<id>.service and can't leave it, so the kernel
// answers, not the program. Plain C++ (no Qt, no Wayfire): the compositor's
// plugins use it, and anything else that only has a process number. (18 Dec 2026)
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/types.h>

/** The id in a line like "0::/user.slice/…/app-zirah-once-1a2b3c4d.service", or "". */
inline std::string zirah_once_id_in(const std::string& cgroup)
{
    static const char before[] = "/app-zirah-once-", after[] = ".service";
    const size_t start = sizeof(before) - 1, rest = sizeof(after) - 1;
    for (size_t at = cgroup.find(before); at != std::string::npos; at = cgroup.find(before, at + 1))
    {
        const std::string id = cgroup.substr(at + start, 8);
        if ((id.size() != 8) || (id.find_first_not_of("0123456789abcdef") != std::string::npos))
        {
            continue;
        }

        const size_t end = at + start + 8;
        if (cgroup.compare(end, rest, after) != 0)
        {
            continue;
        }

        // Its own slice (a container inside the service) may follow; another
        // unit whose name only begins like it may not
        const char next = (end + rest < cgroup.size()) ? cgroup[end + rest] : '\n';
        if ((next == '/') || (next == '\n') || (next == ' '))
        {
            return id;
        }
    }

    return {};
}

/** The once-locker the process is in (8 hex digits), or "". Asks each time: a
 *  process number is only as good as the moment it's looked up. */
inline std::string zirah_once_id(pid_t pid)
{
    if (pid <= 0)
    {
        return {};
    }

    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%ld/cgroup", (long)pid);
    std::FILE *f = std::fopen(path, "re");
    if (!f)
    {
        return {};
    }

    std::string text;
    char part[1024];
    size_t n;
    while ((text.size() < 16384) && ((n = std::fread(part, 1, sizeof(part), f)) > 0))
    {
        text.append(part, n);
    }

    std::fclose(f);
    return zirah_once_id_in(text);
}
