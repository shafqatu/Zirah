#include "nsbind.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef OPEN_TREE_CLONE
#include <linux/mount.h>
#endif

namespace lockers::nsbind
{
namespace
{
constexpr size_t kPath = 256;

struct Step
{
    int kind;
    char path[kPath];
    char target[kPath];
    dev_t rdev;
};

// mkdir -p for the folders above path (inside the box), without following
// links the box may have left there
int makeParents(const char *path)
{
    char buf[kPath];
    const size_t n = strlen(path);
    if (n >= kPath) return ENAMETOOLONG;
    memcpy(buf, path, n + 1);
    for (size_t i = 1; i < n; ++i) {
        if (buf[i] != '/') continue;
        buf[i] = 0;
        struct stat st;
        if (lstat(buf, &st) == 0) {
            if (!S_ISDIR(st.st_mode)) return ENOTDIR;
        } else if (errno != ENOENT || (mkdir(buf, 0755) != 0 && errno != EEXIST)) {
            return errno;
        }
        buf[i] = '/';
    }
    return 0;
}

int unbind(const char *path)
{
    // Stacked binds come off one by one; MNT_DETACH so a program that has the
    // old one open doesn't keep it there
    int n = 0;
    while (umount2(path, MNT_DETACH | UMOUNT_NOFOLLOW) == 0)
        if (++n > 8) break;
    struct stat st;
    if (lstat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 0) unlink(path);
    return n > 0 || errno == EINVAL || errno == ENOENT ? 0 : errno;
}

// The child: only system calls from here on (it was forked from a program with threads)
[[noreturn]] void child(int userFd, int podmanMntFd, int boxMntFd, const Step *steps, int count, int out)
{
    auto fail = [out](int code, int at) {
        const int msg[2] = {-1, code * 100 + at};
        (void)!write(out, msg, sizeof msg);
        _exit(1);
    };
    if (setns(userFd, CLONE_NEWUSER) != 0) fail(errno, 1);
    if (setns(podmanMntFd, CLONE_NEWNS) != 0) fail(errno, 2);
    // Clone the host's files here, in Podman's mount namespace (it sees the host's /dev)
    int trees[64];
    for (int i = 0; i < count && i < 64; ++i) {
        trees[i] = -1;
        if (steps[i].kind != Op::Bind) continue;
        const int fd = open_tree(AT_FDCWD, steps[i].path, OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC | AT_SYMLINK_NOFOLLOW);
        if (fd < 0) { trees[i] = -errno; continue; }
        struct stat st;
        // Only the device asked for: a character device with the numbers the agent saw
        if (fstat(fd, &st) != 0 || !S_ISCHR(st.st_mode) || st.st_rdev != steps[i].rdev) { close(fd); trees[i] = -ESTALE; continue; }
        trees[i] = fd;
    }
    for (int i = 0; i < count && i < 64; ++i) {
        if (steps[i].kind != Op::BindDir) continue;
        trees[i] = -1;
        const int fd = open_tree(AT_FDCWD, steps[i].target, OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC | AT_SYMLINK_NOFOLLOW);
        if (fd < 0) { trees[i] = -errno; continue; }
        struct stat st;
        if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid()) { close(fd); trees[i] = -ESTALE; continue; }
        // Sockets only, and read-only to the box: nothing in it runs, no devices,
        // nothing left there or put in place of a socket (connecting to a socket
        // on a read-only mount still works, as with Flatpak's X11 folder)
        struct mount_attr attr {};
        attr.attr_set = MOUNT_ATTR_RDONLY | MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV | MOUNT_ATTR_NOEXEC;
        if (mount_setattr(fd, "", AT_EMPTY_PATH, &attr, sizeof attr) != 0) { trees[i] = -errno; close(fd); continue; }
        trees[i] = fd;
    }
    for (int i = 0; i < count && i < 64; ++i) {
        if (steps[i].kind != Op::BindFile) continue;
        trees[i] = -1;
        const int fd = open_tree(AT_FDCWD, steps[i].target, OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC | AT_SYMLINK_NOFOLLOW);
        if (fd < 0) { trees[i] = -errno; continue; }
        struct stat st;
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); trees[i] = -ESTALE; continue; }
        // Read only in the box, whatever the host's /usr is
        struct mount_attr attr {};
        attr.attr_set = MOUNT_ATTR_RDONLY | MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV;
        if (mount_setattr(fd, "", AT_EMPTY_PATH, &attr, sizeof attr) != 0) { trees[i] = -errno; close(fd); continue; }
        trees[i] = fd;
    }
    if (setns(boxMntFd, CLONE_NEWNS) != 0) fail(errno, 3);
    if (chdir("/") != 0) fail(errno, 4);
    for (int i = 0; i < count && i < 64; ++i) {
        const Step &s = steps[i];
        int r = 0;
        switch (s.kind) {
        case Op::Unbind:
            r = unbind(s.path);
            if (r == 0 && strcmp(s.path, s.target) == 0) rmdir(s.path);   // the doors' folder (run: target = path)
            break;
        case Op::Bind: {
            if (trees[i] < 0) { r = -trees[i]; break; }
            r = makeParents(s.path);
            if (r) break;
            // The empty file the device is mounted on (tmpfs in the box's own namespace)
            struct stat st;
            if (lstat(s.path, &st) == 0) {
                if (!S_ISREG(st.st_mode) && !S_ISCHR(st.st_mode)) { r = EEXIST; break; }
            } else {
                const int f = open(s.path, O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600);
                if (f < 0) { r = errno; break; }
                close(f);
            }
            if (move_mount(trees[i], "", AT_FDCWD, s.path, MOVE_MOUNT_F_EMPTY_PATH) != 0) r = errno;
            break;
        }
        case Op::BindFile: {
            if (trees[i] < 0) { r = -trees[i]; break; }
            r = makeParents(s.path);
            if (r) break;
            struct stat st;
            if (lstat(s.path, &st) == 0) {
                if (!S_ISREG(st.st_mode)) { r = EEXIST; break; }
            } else {
                const int f = open(s.path, O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0755);
                if (f < 0) { r = errno; break; }
                close(f);
            }
            if (move_mount(trees[i], "", AT_FDCWD, s.path, MOVE_MOUNT_F_EMPTY_PATH) != 0) r = errno;
            break;
        }
        case Op::BindDir: {
            if (trees[i] < 0) { r = -trees[i]; break; }
            r = makeParents(s.path);
            if (r) break;
            struct stat st;
            if (lstat(s.path, &st) == 0) {
                if (!S_ISDIR(st.st_mode)) { r = EEXIST; break; }
            } else if (mkdir(s.path, 0700) != 0) {
                r = errno;
                break;
            }
            if (move_mount(trees[i], "", AT_FDCWD, s.path, MOVE_MOUNT_F_EMPTY_PATH) != 0) r = errno;
            break;
        }
        case Op::Link: {
            r = makeParents(s.path);
            if (r) break;
            struct stat st;
            if (lstat(s.path, &st) == 0) {
                if (!S_ISLNK(st.st_mode)) { r = EEXIST; break; }
                unlink(s.path);
            }
            if (symlink(s.target, s.path) != 0) r = errno;
            break;
        }
        case Op::Unlink: {
            struct stat st;
            if (lstat(s.path, &st) == 0 && S_ISLNK(st.st_mode) && unlink(s.path) != 0) r = errno;
            break;
        }
        }
        const int msg[2] = {i, r};
        (void)!write(out, msg, sizeof msg);
    }
    _exit(0);
}
}   // namespace

std::string doorsFolder(const std::string &leaf)
{
    if (leaf.empty() || leaf.size() > 120 || leaf[0] == '.') return {};
    for (const char ch : leaf)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-'))
            return {};
    return "/run/user/" + std::to_string(getuid()) + "/zirah-box-doors/" + leaf;
}

std::string doorsInBox() { return "/run/user/" + std::to_string(getuid()) + "/zirah-doors"; }
std::string busLinkInBox() { return "/run/user/" + std::to_string(getuid()) + "/bus"; }

bool managedPath(const std::string &path)
{
    auto starts = [&](const char *p) { return path.rfind(p, 0) == 0 && path.size() > strlen(p); };
    if (path.find("/..") != std::string::npos || path.find("//") != std::string::npos) return false;
    // (/dev/usb/lp*: the kernel's printer files, for the printer box, src/printbox/usbagent.cpp)
    return starts("/dev/ttyUSB") || starts("/dev/ttyACM") || starts("/dev/hidraw") || starts("/dev/bus/usb/") || starts("/dev/usb/lp");
}

std::vector<int> run(pid_t conmonPid, pid_t boxPid, const std::vector<Op> &ops, std::string *error)
{
    std::vector<int> results(ops.size(), -1);
    if (error) error->clear();
    if (ops.empty()) return results;
    if (ops.size() > 64) { if (error) *error = "too many steps"; return results; }
    std::vector<Step> steps(ops.size());
    for (size_t i = 0; i < ops.size(); ++i) {
        const Op &o = ops[i];
        // Only paths Zirah manages, and links only under /dev/serial
        const bool linkOk = (o.kind == Op::Link || o.kind == Op::Unlink) && o.path.rfind("/dev/serial/", 0) == 0
                            && o.path.find("/..") == std::string::npos;
        // Zirah's X server for boxes, the box's xdg-open and its browser entry, the Calculator's
        // bridge and skill, and nothing else, each at its one place
        const bool x11Ok = o.kind == Op::BindFile && o.path == kX11InBox && (o.target == kX11Program || o.target == kX11ProgramEl9);
        const bool openOk = o.kind == Op::BindFile && ((o.path == kOpenInBox && o.target == kOpenProgram)
                                                       || (o.path == kBrowserEntryInBox && o.target == kBrowserEntry));
        const bool calcOk = o.kind == Op::BindFile && ((o.target == kCalcProgram && (o.path == kCalcMcpInBox || o.path == kCalcInBox))
                                                       || (o.path == kCalcSkillInBox && o.target == kCalcSkill));
        if (o.kind == Op::BindFile && !x11Ok && !openOk && !calcOk) {
            if (error) *error = "not a file Zirah puts in boxes: " + o.target;
            return results;
        }
        // The box's doors: its own folder of this session's, at their one place, and the
        // link that makes their bus the box's session bus
        const std::string doorsBase = "/run/user/" + std::to_string(getuid()) + "/zirah-box-doors/";
        const bool doorsOk = (o.kind == Op::BindDir && o.path == doorsInBox() && o.target.rfind(doorsBase, 0) == 0
                              && doorsFolder(o.target.substr(doorsBase.size())) == o.target)
                             || (o.kind == Op::Unbind && o.path == doorsInBox() && o.target == o.path)
                             || ((o.kind == Op::Link || o.kind == Op::Unlink) && o.path == busLinkInBox() && o.target == "zirah-doors/bus");
        if (o.kind == Op::BindDir && !doorsOk) {
            if (error) *error = "not a folder Zirah puts in boxes: " + o.target;
            return results;
        }
        if ((!managedPath(o.path) && !linkOk && !x11Ok && !openOk && !doorsOk) || o.path.size() >= kPath || o.target.size() >= kPath) {
            if (error) *error = "not a path Zirah passes: " + o.path;
            return results;
        }
        steps[i].kind = o.kind;
        memcpy(steps[i].path, o.path.c_str(), o.path.size() + 1);
        memcpy(steps[i].target, o.target.c_str(), o.target.size() + 1);
        steps[i].rdev = o.rdev;
    }
    char p[64];
    auto openNs = [&](pid_t pid, const char *what) {
        snprintf(p, sizeof p, "/proc/%d/ns/%s", int(pid), what);
        return open(p, O_RDONLY | O_CLOEXEC);
    };
    const int userFd = openNs(conmonPid, "user"), podmanMnt = openNs(conmonPid, "mnt"), boxMnt = openNs(boxPid, "mnt");
    int pipeFds[2] = {-1, -1};
    auto closeAll = [&] {
        for (int fd : {userFd, podmanMnt, boxMnt, pipeFds[0], pipeFds[1]})
            if (fd >= 0) close(fd);
    };
    if (userFd < 0 || podmanMnt < 0 || boxMnt < 0) {
        if (error) *error = std::string("can't reach the box's namespaces: ") + strerror(errno);
        closeAll();
        return results;
    }
    if (pipe2(pipeFds, O_CLOEXEC) != 0) { if (error) *error = strerror(errno); closeAll(); return results; }
    const pid_t pid = fork();
    if (pid < 0) { if (error) *error = strerror(errno); closeAll(); return results; }
    if (pid == 0) child(userFd, podmanMnt, boxMnt, steps.data(), int(steps.size()), pipeFds[1]);
    close(pipeFds[1]);
    pipeFds[1] = -1;
    int msg[2];
    while (read(pipeFds[0], msg, sizeof msg) == sizeof msg) {
        if (msg[0] == -1) {
            static const char *where[] = {"", "joining Podman's user namespace", "joining Podman's mount namespace", "joining the box's mount namespace", "chdir"};
            if (error) *error = std::string(where[msg[1] % 100 < 5 ? msg[1] % 100 : 0]) + ": " + strerror(msg[1] / 100);
        } else if (msg[0] >= 0 && size_t(msg[0]) < results.size()) {
            results[msg[0]] = msg[1];
        }
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    closeAll();
    return results;
}

std::vector<Mount> managedMounts(pid_t boxPid, bool *ok)
{
    std::vector<Mount> out;
    char p[64];
    snprintf(p, sizeof p, "/proc/%d/mountinfo", int(boxPid));
    FILE *f = fopen(p, "re");
    if (ok) *ok = f != nullptr;
    if (!f) return out;
    char *line = nullptr;
    size_t cap = 0;
    while (getline(&line, &cap, f) > 0) {
        // ID PARENT MAJ:MIN ROOT MOUNTPOINT OPTIONS [OPTIONAL…] - FSTYPE SOURCE SUPER
        std::string l(line);
        const size_t dash = l.find(" - ");
        if (dash == std::string::npos || l.compare(dash + 3, 9, "devtmpfs ") != 0) continue;
        std::vector<std::string> f4;
        size_t at = 0;
        for (int k = 0; k < 5 && at < dash; ++k) {
            const size_t sp = l.find(' ', at);
            f4.push_back(l.substr(at, sp - at));
            at = sp + 1;
        }
        if (f4.size() < 5) continue;
        Mount m{f4[4], f4[3], false};
        const std::string del = "//deleted";
        if (m.source.size() > del.size() && m.source.compare(m.source.size() - del.size(), del.size(), del) == 0) {
            m.deleted = true;
            m.source.resize(m.source.size() - del.size());
        }
        if (managedPath(m.path)) out.push_back(m);
    }
    free(line);
    fclose(f);
    return out;
}
}
