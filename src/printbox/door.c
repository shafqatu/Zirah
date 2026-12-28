/* zirah-printbox-door: the printer box's scanner door (docs/design.md, "The
 * printer box"; the board's pick P7).
 *
 * A maker's scanner driver runs in the printer box, behind its walls; its
 * saned listens only on the box's own 127.0.0.1. On this computer,
 * zirah-printbox-scan.socket listens on 127.0.0.1:6566 (SANE's port) and on
 * saned's data ports 6567-6574, and starts this program for each
 * connection (Accept=yes; the connection is its standard input). It:
 *
 *   1. finds who connected: the socket at the other end of the connection
 *      (/proc/net/tcp, by the two ports) and the processes that hold it
 *      (/proc/PID/fd);
 *   2. lets in only Zirah Scan's walled helper: every one of those processes
 *      must run under the AppArmor profile zirah-scan-helper, enforced (Zirah
 *      Scan itself has no network at all; scanimage runs inside its helper).
 *      Anything else on this computer, any person's program, gets nothing;
 *   3. finds the box's network: a process of zirah-printbox.service (saned
 *      itself when it's there) whose network belongs to a user namespace of
 *      the box's own account, zirah-printbox;
 *   4. connects there, to the same port on the box's 127.0.0.1, and carries
 *      the bytes both ways until either end closes.
 *
 * It runs as root (it reads other processes' sockets and enters the box's
 * network), only system calls, nothing else. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/nsfs.h>
#include <netinet/in.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define BOX_CGROUP "/sys/fs/cgroup/system.slice/zirah-printbox.service"
#define HELPER_LABEL "zirah-scan-helper (enforce)"
#define PORT_FIRST 6566
#define PORT_LAST 6574

static void say(const char *what)
{
    fprintf(stderr, "zirah-printbox-door: %s\n", what);
}

/* The inode of the socket whose local end is 127.0.0.1:local and remote end
 * 127.0.0.1:remote, from /proc/net/tcp (0 when there's none) */
static unsigned long socket_inode(unsigned local, unsigned remote)
{
    FILE *f = fopen("/proc/net/tcp", "re");
    if (!f) return 0;
    char line[512];
    unsigned long found = 0;
    if (!fgets(line, sizeof line, f)) {
        fclose(f);
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        unsigned la, lp, ra, rp, st;
        unsigned long inode;
        /* sl local rem st tx:rx tr:when retrnsmt uid timeout inode */
        if (sscanf(line, " %*d: %8X:%4X %8X:%4X %2X %*s %*s %*s %*u %*u %lu", &la, &lp, &ra, &rp, &st, &inode) != 6) continue;
        /* 127.0.0.1 as the kernel writes it (in the machine's own byte order) */
        if (la != htonl(INADDR_LOOPBACK) || ra != htonl(INADDR_LOOPBACK)) continue;
        if (lp == local && rp == remote && inode != 0) {
            found = inode;
            break;
        }
    }
    fclose(f);
    return found;
}

/* Every process holding the socket must be Zirah Scan's helper; at least one does */
static int only_scan_helper(unsigned long inode)
{
    char want[64];
    snprintf(want, sizeof want, "socket:[%lu]", inode);
    DIR *proc = opendir("/proc");
    if (!proc) return 0;
    int holders = 0, others = 0;
    const pid_t self = getpid();
    struct dirent *e;
    while ((e = readdir(proc))) {
        char *end;
        const long pid = strtol(e->d_name, &end, 10);
        if (*end || pid <= 0 || pid == self) continue;
        char path[64];
        snprintf(path, sizeof path, "/proc/%ld/fd", pid);
        DIR *fds = opendir(path);
        if (!fds) continue;
        int holds = 0;
        struct dirent *fe;
        while (!holds && (fe = readdir(fds))) {
            if (fe->d_name[0] == '.') continue;
            char link[96], target[64];
            snprintf(link, sizeof link, "/proc/%ld/fd/%s", pid, fe->d_name);
            const ssize_t n = readlink(link, target, sizeof target - 1);
            if (n <= 0) continue;
            target[n] = 0;
            holds = strcmp(target, want) == 0;
        }
        closedir(fds);
        if (!holds) continue;
        ++holders;
        char label[256] = "";
        snprintf(path, sizeof path, "/proc/%ld/attr/apparmor/current", pid);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            snprintf(path, sizeof path, "/proc/%ld/attr/current", pid);
            fd = open(path, O_RDONLY | O_CLOEXEC);
        }
        if (fd >= 0) {
            const ssize_t n = read(fd, label, sizeof label - 1);
            label[n > 0 ? n : 0] = 0;
            close(fd);
        }
        label[strcspn(label, "\n")] = 0;
        if (strcmp(label, HELPER_LABEL) != 0) ++others;
    }
    closedir(proc);
    return holders > 0 && others == 0;
}

/* The uid that owns the user namespace a network namespace belongs to (-1 when unknown) */
static long netns_owner(int netns)
{
    const int userns = ioctl(netns, NS_GET_USERNS);
    if (userns < 0) return -1;
    uid_t uid = (uid_t)-1;
    const int r = ioctl(userns, NS_GET_OWNER_UID, &uid);
    close(userns);
    return r == 0 ? (long)uid : -1;
}

/* One process of the box (in the unit's cgroup or one under it), saned when it's there,
 * whose network isn't this computer's own and belongs to the box's account */
static int box_netns_in(const char *dir, uid_t account, const struct stat *host, int depth, int *best_is_saned)
{
    int best = -1;
    char path[512];
    snprintf(path, sizeof path, "%s/cgroup.procs", dir);
    FILE *f = fopen(path, "re");
    if (f) {
        long pid;
        while (fscanf(f, "%ld", &pid) == 1) {
            char ns[64], comm[64] = "";
            snprintf(ns, sizeof ns, "/proc/%ld/ns/net", pid);
            const int fd = open(ns, O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            struct stat st;
            if (fstat(fd, &st) != 0 || (st.st_dev == host->st_dev && st.st_ino == host->st_ino) || netns_owner(fd) != (long)account) {
                close(fd);
                continue;
            }
            snprintf(ns, sizeof ns, "/proc/%ld/comm", pid);
            const int cf = open(ns, O_RDONLY | O_CLOEXEC);
            if (cf >= 0) {
                const ssize_t n = read(cf, comm, sizeof comm - 1);
                comm[n > 0 ? n : 0] = 0;
                comm[strcspn(comm, "\n")] = 0;
                close(cf);
            }
            const int saned = strcmp(comm, "saned") == 0;
            if (best < 0 || (saned && !*best_is_saned)) {
                if (best >= 0) close(best);
                best = fd;
                *best_is_saned = saned;
            } else {
                close(fd);
            }
            if (*best_is_saned) break;
        }
        fclose(f);
    }
    if (depth < 6 && !*best_is_saned) {
        DIR *d = opendir(dir);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) && !*best_is_saned) {
                if (e->d_name[0] == '.' || e->d_type != DT_DIR) continue;
                char sub[512];
                if (snprintf(sub, sizeof sub, "%s/%s", dir, e->d_name) >= (int)sizeof sub) continue;
                int saned = 0;
                const int fd = box_netns_in(sub, account, host, depth + 1, &saned);
                if (fd < 0) continue;
                if (best < 0 || (saned && !*best_is_saned)) {
                    if (best >= 0) close(best);
                    best = fd;
                    *best_is_saned = saned;
                } else {
                    close(fd);
                }
            }
            closedir(d);
        }
    }
    return best;
}

/* Bytes both ways until either end is done */
static void relay(int a, int b)
{
    char buf[65536];
    struct pollfd p[2] = {{a, POLLIN, 0}, {b, POLLIN, 0}};
    int open_a = 1, open_b = 1;
    while (open_a || open_b) {
        p[0].fd = open_a ? a : -1;
        p[1].fd = open_b ? b : -1;
        /* ten minutes without a byte: a scanner that went away */
        const int n = poll(p, 2, 10 * 60 * 1000);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return;
        }
        for (int i = 0; i < 2; ++i) {
            if (!(p[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const int from = i == 0 ? a : b, to = i == 0 ? b : a;
            const ssize_t got = read(from, buf, sizeof buf);
            if (got <= 0) {
                /* that end is done: tell the other, and keep its answer coming */
                shutdown(to, SHUT_WR);
                if (i == 0) open_a = 0;
                else open_b = 0;
                if (got < 0) return;
                continue;
            }
            for (ssize_t off = 0; off < got;) {
                const ssize_t w = write(to, buf + off, (size_t)(got - off));
                if (w < 0) {
                    if (errno == EINTR) continue;
                    return;
                }
                off += w;
            }
        }
    }
}

int main(void)
{
    const int client = 0;
    struct sockaddr_in me, peer;
    socklen_t ml = sizeof me, pl = sizeof peer;
    if (getsockname(client, (struct sockaddr *)&me, &ml) != 0 || getpeername(client, (struct sockaddr *)&peer, &pl) != 0
        || me.sin_family != AF_INET || peer.sin_family != AF_INET) {
        say("not a connection on 127.0.0.1");
        return 1;
    }
    const unsigned port = ntohs(me.sin_port), from = ntohs(peer.sin_port);
    if (port < PORT_FIRST || port > PORT_LAST || peer.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) {
        say("not one of SANE's ports");
        return 1;
    }
    /* 1, 2: only Zirah Scan's walled helper */
    const unsigned long inode = socket_inode(from, port);
    if (!inode || !only_scan_helper(inode)) {
        say("refused: only Zirah Scan reaches the printer box's scanners");
        return 1;
    }
    /* 3: the box's network */
    const struct passwd *pw = getpwnam("zirah-printbox");
    struct stat host;
    if (!pw || pw->pw_uid == 0 || stat("/proc/self/ns/net", &host) != 0) {
        say("the printer box's account is missing");
        return 1;
    }
    int saned = 0;
    const int netns = box_netns_in(BOX_CGROUP, pw->pw_uid, &host, 0, &saned);
    if (netns < 0) {
        say("the printer box isn't running");
        return 1;
    }
    if (setns(netns, CLONE_NEWNET) != 0) {
        say("couldn't enter the printer box's network");
        return 1;
    }
    close(netns);
    /* 4: the same port in the box, and the bytes both ways */
    const int box = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr = {htonl(INADDR_LOOPBACK)}};
    if (box < 0 || connect(box, (struct sockaddr *)&to, sizeof to) != 0) {
        say(port == PORT_FIRST ? "the printer box's scanner service isn't answering" : "the printer box's scanner isn't sending");
        return 1;
    }
    relay(client, box);
    close(box);
    return 0;
}
