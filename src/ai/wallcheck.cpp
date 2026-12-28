// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-ai-wallcheck: run by zirah-ai-engine*.service just before the
// engine, inside the very same walls (docs/design.md, "Built-in AI"). It
// tries to get out every way the engine shouldn't, and refuses the start
// (exit 1) if any works: a network socket, a network device other than the
// loopback, the system's own local sockets, the home folders, writing to the system, rights it shouldn't
// have. Zirah shows "Checked at every start" only because this passed.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int failures;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "walled:" : "OPEN:  ", what);
    if (!ok) failures++;
}

// A socket of this family must not even be made (the kernel refuses it)
static int refused(int family, int type)
{
    int fd = socket(family, type | SOCK_CLOEXEC, 0);
    if (fd < 0) return 1;
    // Made anyway: then it must not reach anything
    // Made anyway: a network socket at all is a hole in the wall
    close(fd);
    return 0;
}

static int only_loopback(void)
{
    FILE *f = fopen("/proc/net/dev", "r");
    if (!f) return 1;   // no network devices to read at all
    char line[512];
    int others = 0, n = 0;
    while (fgets(line, sizeof line, f)) {
        if (++n <= 2) continue;     // the two heading lines
        char *colon = strchr(line, ':');
        if (!colon) continue;
        *colon = 0;
        char *name = line;
        while (*name == ' ') name++;
        if (strcmp(name, "lo") != 0) others++;
    }
    fclose(f);
    return others == 0;
}

static int unreadable(const char *dir)
{
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return 1;
    close(fd);
    return 0;
}

// A local socket of the system's must not answer (the service hides it)
static int unreachable(const char *path)
{
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 1;
    struct sockaddr_un a = {};
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, path, sizeof a.sun_path - 1);
    const int ok = connect(fd, (const struct sockaddr *)&a, sizeof a) != 0;
    close(fd);
    return ok;
}

static int unwritable(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return 1;
    close(fd);
    unlink(path);
    return 0;
}

int main(void)
{
    check(refused(AF_INET, SOCK_STREAM), "no IPv4 sockets");
    check(refused(AF_INET6, SOCK_STREAM), "no IPv6 sockets");
    check(refused(AF_INET, SOCK_DGRAM), "no IPv4 datagrams (names can't be looked up)");
    check(refused(AF_NETLINK, SOCK_RAW), "no netlink (can't see or change the network)");
    check(refused(AF_PACKET, SOCK_RAW), "no raw packets");
    check(only_loopback(), "no network devices but its own loopback");
    check(unreadable("/home"), "home folders hidden");
    check(unreadable("/root"), "root's folder hidden");
    check(unwritable("/usr/.zirah-ai-wallcheck"), "the system can't be written");
    check(unwritable("/etc/.zirah-ai-wallcheck"), "settings can't be written");
    check(unwritable("/var/lib/zirah-ai/models/.zirah-ai-wallcheck"), "models can't be changed");
    check(unreachable("/run/dbus/system_bus_socket"), "the system's message bus out of reach");
    check(unreachable("/run/avahi-daemon/socket"), "Avahi (.local names) out of reach");
    check(unreachable("/run/cups/cups.sock"), "the printers out of reach");
    check(geteuid() != 0, "not root");
    check(prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1, "can't gain rights");
    fflush(stdout);
    if (failures) {
        fprintf(stderr, "zirah-ai-wallcheck: %d way(s) out are open; the engine is not started\n", failures);
        return 1;
    }
    return 0;
}
