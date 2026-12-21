#pragma once
// Zirah's walled apps start behind zirah-seal's walls (src/seal): their own
// user and mount namespaces, in which the session bus, systemd's sockets and
// other programs' sockets aren't there at all (on Debian's 6.12 kernel
// AppArmor can't keep an app from connecting to them). Call this first thing
// in main(), before Qt starts and before anything is read:
//
//   zirah::seal("reader", argc, argv);
//
// Sealed already (its /run/user/<uid> is its own folder, zirah-apps/<spec>,
// as /proc/self/mountinfo shows): it returns. Otherwise the process becomes
// `zirah-seal SPEC -- ARGS…`, which starts the program again, sealed. That
// fails rather than run unwalled. Programs run from a build folder (not
// /usr) aren't sealed, and ZIRAH_SEAL=off turns it off for tests (a program
// already inside the walls stays inside them). Header only, no Qt.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace zirah
{
/** True when this process is inside zirah-seal's walls for `spec`. */
inline bool sealedAs(const char *spec)
{
    const int fd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    std::string all;
    char buf[8192];
    for (ssize_t n; (n = ::read(fd, buf, sizeof buf)) > 0;) all.append(buf, size_t(n));
    ::close(fd);
    // "<id> <parent> <major:minor> <root> <mount point> …": /run/user/<uid>
    // shown from the app's own folder on the runtime folder's file system
    const std::string mountPoint = "/run/user/" + std::to_string(::getuid());
    const std::string root = std::string("/zirah-apps/") + spec;
    size_t start = 0;
    while (start < all.size()) {
        size_t end = all.find('\n', start);
        if (end == std::string::npos) end = all.size();
        const std::string line = all.substr(start, end - start);
        start = end + 1;
        std::vector<std::string> fields;
        size_t a = 0;
        while (fields.size() < 5 && a < line.size()) {
            size_t b = line.find(' ', a);
            if (b == std::string::npos) b = line.size();
            fields.push_back(line.substr(a, b - a));
            a = b + 1;
        }
        if (fields.size() == 5 && fields[3] == root && fields[4] == mountPoint) return true;
    }
    return false;
}

/** Start again behind zirah-seal's walls for `spec`, unless already there. */
inline void seal(const char *spec, int argc, char **argv)
{
    if (const char *off = std::getenv("ZIRAH_SEAL"); off && std::strcmp(off, "off") == 0) return;
    char exe[4096];
    const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    exe[n] = 0;
    if (std::strncmp(exe, "/usr/", 5) != 0) return;   // a build folder's: tests and development
    if (sealedAs(spec)) return;
    std::vector<char *> args{const_cast<char *>("zirah-seal"), const_cast<char *>(spec), const_cast<char *>("--")};
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    ::execv("/usr/libexec/zirah-seal", args.data());
    std::fprintf(stderr, "%s: can't start behind its walls (/usr/libexec/zirah-seal: %s)\n", exe, std::strerror(errno));
    ::_exit(70);
}
}
