#include "trust.hpp"

#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <grp.h>
#include <linux/openat2.h>
#include <map>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <vector>

namespace zirah_trust
{
namespace
{
// Variables that make a program load code it wasn't built with. A trusted
// program started with one of these could be made to do anything.
const char *const loader_variables[] = {
    "LD_PRELOAD=", "LD_LIBRARY_PATH=", "LD_AUDIT=",
    "QT_PLUGIN_PATH=", "QT_QPA_PLATFORM_PLUGIN_PATH=", "QML_IMPORT_PATH=", "QML2_IMPORT_PATH=",
    "LIBGL_DRIVERS_PATH=", "GBM_BACKENDS_PATH=", "__EGL_VENDOR_LIBRARY_DIRS=",
    "__EGL_VENDOR_LIBRARY_FILENAMES=", "SPA_PLUGIN_DIR=", "PIPEWIRE_MODULE_DIR=",
};

bool same_file(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

std::string proc(pid_t pid)
{
    return "/proc/" + std::to_string(pid);
}
}

std::string read_file(const std::string& path, size_t limit)
{
    std::ifstream in(path, std::ios::binary);
    std::string data;
    char buf[4096];
    while (in && data.size() < limit)
    {
        in.read(buf, sizeof(buf));
        data.append(buf, in.gcount());
    }

    return data;
}

namespace
{
bool is_usr_path(const char *path)
{
    return strncmp(path, "/usr/", 5) == 0;
}

// Anonymous devices /usr's files were on, each held by a descriptor kept for
// good (trust.hpp: a pinned superblock keeps its number)
std::map<dev_t, int>& pinned()
{
    static std::map<dev_t, int> devices;
    return devices;
}

void pin(const char *path, dev_t dev)
{
    if ((major(dev) != 0) || pinned().count(dev))
    {
        return;
    }

    const int fd = open(path, O_PATH | O_CLOEXEC);
    struct stat st;
    if ((fd < 0) || (fstat(fd, &st) != 0) || (st.st_dev != dev))
    {
        if (fd >= 0)
        {
            close(fd);
        }

        return;
    }

    pinned()[dev] = fd;
}

// A real block device mounted at /usr now (the covered ones too); @whole:
// the whole file system, as the image's /usr is (a folder of one, such as a
// bind of the root file system's, holds other files too)
bool usr_block_device(dev_t dev, bool whole = false)
{
    if (major(dev) == 0)
    {
        return false;
    }

    std::istringstream info(read_file("/proc/self/mountinfo"));
    for (std::string line; std::getline(info, line);)
    {
        std::istringstream fields(line);
        std::string id, parent, majmin, root, mountpoint;
        fields >> id >> parent >> majmin >> root >> mountpoint;
        unsigned maj = 0, min = 0;
        if ((mountpoint == "/usr") && (!whole || (root == "/")) && (sscanf(majmin.c_str(), "%u:%u", &maj, &min) == 2) &&
            (makedev(maj, min) == dev))
        {
            return true;
        }
    }

    return false;
}

// This process is in the computer's own user namespace: every user id mapped
// as it is. A namespace an ordinary user makes maps their own id, or their
// subordinate range, never all of them; only root can.
bool initial_user_namespace()
{
    std::istringstream map(read_file("/proc/self/uid_map", 4096));
    unsigned long long inside = 1, outside = 1, count = 0;
    std::string rest;
    return (map >> inside >> outside >> count) && !(map >> rest) && (inside == 0) && (outside == 0) && (count == 4294967295ULL);
}

// Where root keeps the merges of /usr that were replaced (zirah-keep-merge):
// one mount each, /run/zirah/usr-merges/<n>
constexpr char kKeptMerges[] = "/run/zirah/usr-merges/";

struct kept_merge
{
    std::string dir;
    dev_t dev;   // the overlay's own: its directories', and its files' in maps lines
};

// The merges root keeps, as this process's mount table lists them: a whole
// overlay (mounted from its root) at /run/zirah/usr-merges/<n>. None unless
// this process is in the computer's own user namespace: then nobody but root
// mounts anything in its mount namespace (a namespace an ordinary user makes
// is theirs, and so is everything mounted in it).
std::vector<kept_merge> kept_merges()
{
    std::vector<kept_merge> kept;
    if (!initial_user_namespace())
    {
        return kept;
    }

    const size_t prefix = sizeof(kKeptMerges) - 1;
    std::istringstream info(read_file("/proc/self/mountinfo"));
    for (std::string line; std::getline(info, line);)
    {
        // "id parent major:minor root mountpoint options [optional…] - type source …"
        std::istringstream fields(line);
        std::string id, parent, majmin, root, mountpoint, field, type;
        fields >> id >> parent >> majmin >> root >> mountpoint;
        while ((fields >> field) && (field != "-"))
        {
        }

        fields >> type;
        unsigned maj = 1, min = 0;
        if ((type != "overlay") || (root != "/") || (mountpoint.compare(0, prefix, kKeptMerges) != 0) ||
            (mountpoint.size() == prefix) || (mountpoint.find_first_not_of("0123456789", prefix) != std::string::npos) ||
            (sscanf(majmin.c_str(), "%u:%u", &maj, &min) != 2) || (maj != 0))
        {
            continue;
        }

        kept.push_back({mountpoint, makedev(maj, min)});
    }

    return kept;
}

// A kept merge's root, opened O_PATH: -1 unless it's that very overlay's (a
// mount on top of it, or another one there since, has another device)
int open_kept(const kept_merge& merge)
{
    const int fd = open(merge.dir.c_str(), O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if ((fd >= 0) && ((fstat(fd, &st) != 0) || (st.st_dev != merge.dev)))
    {
        close(fd);
        return -1;
    }

    return fd;
}

// Pins every merge root keeps (its own device: code mapped from it), held by
// its root directory
void pin_kept_merges()
{
    for (const kept_merge& merge : kept_merges())
    {
        if (pinned().count(merge.dev))
        {
            continue;
        }

        const int fd = open_kept(merge);
        if (fd >= 0)
        {
            pinned()[merge.dev] = fd;
        }
    }
}

// runs()'s kept merges (trust.hpp): @have, a process's file on an anonymous
// device this process never pinned, is /usr's @path in a merge root keeps.
// True, with its device pinned by that very file, when it is.
bool pin_kept_file(const char *path, const struct stat& have)
{
    for (const kept_merge& merge : kept_merges())
    {
        const int dir = open_kept(merge);
        if (dir < 0)
        {
            continue;
        }

        // Inside the merge only: no absolute link, no "..", no other mount
        struct open_how how{};
        how.flags = O_PATH | O_CLOEXEC;
        how.resolve = RESOLVE_BENEATH | RESOLVE_NO_XDEV | RESOLVE_NO_MAGICLINKS;
        const int fd = static_cast<int>(syscall(SYS_openat2, dir, path + 5, &how, sizeof(how)));   // (after "/usr/")
        struct stat st;
        if ((fd < 0) || (fstat(fd, &st) != 0) || !S_ISREG(st.st_mode) || !same_file(st, have) || (st.st_size != have.st_size) ||
            (st.st_mtim.tv_sec != have.st_mtim.tv_sec) || (st.st_mtim.tv_nsec != have.st_mtim.tv_nsec))
        {
            if (fd >= 0)
            {
                close(fd);
            }

            close(dir);
            continue;
        }

        pinned()[have.st_dev] = fd;
        if (pinned().count(merge.dev))
        {
            close(dir);
        }
        else
        {
            pinned()[merge.dev] = dir;
        }

        return true;
    }

    return false;
}
}

void pin_system_layers()
{
    struct stat st;
    // The merge itself: its directories, and every file in its maps lines,
    // show the overlay's own device
    if (stat("/usr", &st) == 0)
    {
        pin("/usr", st.st_dev);
    }

    // Each layer: its files' device (stat, /proc/<pid>/exe)
    if (stat("/usr/lib/os-release", &st) == 0)
    {
        pin("/usr/lib/os-release", st.st_dev);
    }

    const std::string dir = "/usr/lib/extension-release.d";
    if (DIR *d = opendir(dir.c_str()))
    {
        while (const dirent *e = readdir(d))
        {
            const std::string name = e->d_name;
            if (name.rfind("extension-release.", 0) != 0)
            {
                continue;
            }

            const std::string file = dir + "/" + name;
            if ((stat(file.c_str(), &st) == 0) && S_ISREG(st.st_mode))
            {
                pin(file.c_str(), st.st_dev);
            }
        }

        closedir(d);
    }

    // The merges replaced since, which root keeps (trust.hpp)
    pin_kept_merges();
}

bool in_initial_user_namespace()
{
    return initial_user_namespace();
}

bool system_code(const std::string& path, const std::string& device, const std::string& inode, const std::string& exe)
{
    unsigned maj = 0, min = 0;
    char *end = nullptr;
    const unsigned long long ino = strtoull(inode.c_str(), &end, 10);
    if ((sscanf(device.c_str(), "%x:%x", &maj, &min) != 2) || inode.empty() || (*end != '\0'))
    {
        return false;
    }

    // A merge of /usr this process pinned: the one now, earlier ones it saw,
    // and the ones root keeps (its own device, whatever path a line shows)
    const dev_t dev = makedev(maj, min);
    if ((major(dev) == 0) && (pinned().count(dev) > 0))
    {
        return true;
    }

    // The very file at that path now: /usr's (the image's erofs, or a
    // development image's root file system) or the program file itself. A
    // path alone says nothing: a file mapped from another namespace's mount
    // shows that namespace's path ("/usr/lib/…" of someone's own)
    struct stat st;
    if (((path.rfind("/usr/", 0) == 0) || (path == exe)) && (stat(path.c_str(), &st) == 0) && S_ISREG(st.st_mode) &&
        (st.st_dev == dev) && (static_cast<unsigned long long>(st.st_ino) == ino))
    {
        return true;
    }

    // The image's own /usr from before a merge covered it: a whole file
    // system mounted at /usr now (read-only, signed), with nothing else on it
    return usr_block_device(dev, true);
}

void remember_system_file(const char *path)
{
    struct stat st;
    if (is_usr_path(path) && (stat(path, &st) == 0))
    {
        pin(path, st.st_dev);
    }

    pin_system_layers();
}

bool runs(pid_t pid, const char *path)
{
    struct stat want, have;
    if ((pid <= 0) || (stat(path, &want) != 0) || (stat((proc(pid) + "/exe").c_str(), &have) != 0))
    {
        return false;
    }

    if (same_file(want, have))
    {
        if (is_usr_path(path))
        {
            pin(path, want.st_dev);
        }

        return true;
    }

    if (!is_usr_path(path))
    {
        return false;
    }

    // /usr merged again since the process started (trust.hpp)
    if (major(want.st_dev) == 0 && !pinned().count(want.st_dev))
    {
        pin_system_layers();
    }

    pin(path, want.st_dev);
    const bool same = S_ISREG(want.st_mode) && S_ISREG(have.st_mode) && (want.st_ino == have.st_ino) &&
                      (want.st_size == have.st_size) && (want.st_mtim.tv_sec == have.st_mtim.tv_sec) &&
                      (want.st_mtim.tv_nsec == have.st_mtim.tv_nsec);
    if (!same)
    {
        return false;
    }

    if (major(have.st_dev) != 0)
    {
        return usr_block_device(have.st_dev);
    }

    // A merge this process pinned, or one root keeps (trust.hpp)
    return (pinned().count(have.st_dev) > 0) || pin_kept_file(path, have);
}

std::string exe_of(pid_t pid)
{
    char exe[4096];
    const ssize_t n = (pid > 0) ? readlink((proc(pid) + "/exe").c_str(), exe, sizeof(exe) - 1) : -1;
    return n > 0 ? std::string(exe, n) : std::string();
}

namespace
{
// "pid (name) state ppid ...": the name can hold spaces and brackets
std::string stat_line(pid_t pid)
{
    return pid > 0 ? read_file(proc(pid) + "/stat", 4096) : std::string();
}
}

pid_t parent_of(pid_t pid)
{
    const std::string stat = stat_line(pid);
    const size_t close = stat.rfind(')');
    if (close == std::string::npos)
    {
        return 0;
    }

    std::istringstream fields(stat.substr(close + 1));
    std::string state;
    long ppid = 0;
    fields >> state >> ppid;
    return static_cast<pid_t>(ppid);
}

std::string comm_of(pid_t pid)
{
    const std::string stat = stat_line(pid);
    const size_t open = stat.find('('), close = stat.rfind(')');
    if ((open == std::string::npos) || (close == std::string::npos) || (close < open))
    {
        return "";
    }

    return stat.substr(open + 1, close - open - 1);
}

bool traced(pid_t pid)
{
    std::istringstream status(read_file(proc(pid) + "/status"));
    for (std::string line; std::getline(status, line);)
    {
        if (line.rfind("TracerPid:", 0) == 0)
        {
            return strtol(line.c_str() + 10, nullptr, 10) != 0;
        }
    }

    // Gone, or no status to read: as good as traced
    return true;
}

bool runs_plainly(pid_t pid, const char *path)
{
    if (!runs(pid, path) || traced(pid))
    {
        return false;
    }

    for (const char *ns : {"/ns/mnt", "/ns/user"})
    {
        struct stat first, theirs;
        if ((stat((proc(1) + ns).c_str(), &first) != 0) || (stat((proc(pid) + ns).c_str(), &theirs) != 0) || !same_file(first, theirs))
        {
            return false;
        }
    }

    // (a '\0' before each: the first variable counts like the others)
    const std::string env = std::string(1, '\0') + read_file(proc(pid) + "/environ");
    for (auto var : loader_variables)
    {
        if (env.find(std::string(1, '\0') + var) != std::string::npos)
        {
            return false;
        }
    }

    return env.size() > 1 && runs(pid, path);
}

std::string root_mount(std::istream& table)
{
    for (std::string line; std::getline(table, line);)
    {
        // id, parent's id, device, the mount's own root, where it is (from the
        // process's root; a space in a name is "\040", so none splits a field)
        size_t at = 0;
        for (int field = 0; field < 4 && at != std::string::npos; ++field)
        {
            at = line.find(' ', at);
            at = (at == std::string::npos) ? at : at + 1;
        }
        if ((at != std::string::npos) && (line.compare(at, 2, "/ ") == 0))
        {
            return line;
        }
    }

    return "";
}

bool has_mount(std::istream& table, const std::string& mount)
{
    for (std::string line; !mount.empty() && std::getline(table, line);)
    {
        if (line == mount)
        {
            return true;
        }
    }

    return false;
}

bool same_root_mount(const std::function<std::string()>& reference_root, const std::function<bool(const std::string&)>& theirs_have)
{
    for (int look = 0; look < 5; ++look)
    {
        if (look > 0)
        {
            // (10, 20, 40, 80 ms: a remount of "/" changes its line for a moment)
            usleep(useconds_t(10000) << (look - 1));
        }

        const std::string before = reference_root();
        if (before.empty())
        {
            return false;
        }

        const bool have = theirs_have(before);
        if (have && (reference_root() == before))
        {
            return true;
        }
    }

    return false;
}

bool same_mounts(pid_t reference, pid_t pid)
{
    if ((reference <= 0) || (pid <= 0))
    {
        return false;
    }

    const std::string theirs = proc(pid) + "/mountinfo";
    const std::string ours = proc(reference) + "/mountinfo";
    return same_root_mount(
        [&] {
            std::ifstream table(ours);
            return root_mount(table);
        },
        [&](const std::string& mount) {
            std::ifstream table(theirs);
            return has_mount(table, mount);
        });
}

bool runs_plainly_by_mounts(pid_t pid, const char *path)
{
    if (!runs(pid, path) || traced(pid) || !initial_user_namespace())
    {
        return false;
    }

    struct stat ours, theirs;
    if ((stat("/proc/self/ns/user", &ours) != 0) || (stat((proc(pid) + "/ns/user").c_str(), &theirs) != 0) ||
        !same_file(ours, theirs) || !same_mounts(1, pid))
    {
        return false;
    }

    // (a '\0' before each: the first variable counts like the others)
    const std::string env = std::string(1, '\0') + read_file(proc(pid) + "/environ");
    for (auto var : loader_variables)
    {
        if (env.find(std::string(1, '\0') + var) != std::string::npos)
        {
            return false;
        }
    }

    return env.size() > 1 && runs(pid, path);
}

std::string distrust(pid_t pid, const std::string& exe)
{
    const std::string dir = proc(pid);

    // Another mount namespace could put other libraries at the same paths.
    struct stat ours, theirs;
    if ((stat("/proc/self/ns/mnt", &ours) != 0) || (stat((dir + "/ns/mnt").c_str(), &theirs) != 0) ||
        !same_file(ours, theirs))
    {
        return "runs in another mount namespace";
    }

    // Nor one of its own: in a user namespace a process made itself, it may
    // point /proc/<pid>/exe at any program it likes (prctl PR_SET_MM_MAP
    // needs only CAP_CHECKPOINT_RESTORE there), and map code from mounts of
    // its own
    if ((stat("/proc/self/ns/user", &ours) != 0) || (stat((dir + "/ns/user").c_str(), &theirs) != 0) ||
        !same_file(ours, theirs))
    {
        return "runs in another user namespace";
    }

    if (traced(pid))
    {
        return "is being traced";
    }

    const std::string env = read_file(dir + "/environ");
    for (size_t start = 0; start < env.size();)
    {
        size_t end = env.find('\0', start);
        if (end == std::string::npos)
        {
            end = env.size();
        }

        for (auto var : loader_variables)
        {
            if (env.compare(start, strlen(var), var) == 0)
            {
                return std::string("was started with ") + std::string(var, strlen(var) - 1);
            }
        }

        start = end + 1;
    }

    // Code mapped from outside /usr (a preloaded or dlopened library from a
    // home folder, a memfd) means someone else's code is in there. The one
    // exception is the QML engine's own compiled JavaScript, which Qt keeps
    // in a memfd it names itself (the shell has it once it has run a while);
    // getting other code in would take the loader variables above or
    // attaching to the program, which the kernel refuses (ptrace_scope 1).
    // /usr's layers as merged now (trust.hpp: code mapped from an earlier
    // merge shows with a pinned layer's device)
    pin_system_layers();
    std::istringstream maps(read_file(dir + "/maps", 8 << 20));
    for (std::string line; std::getline(maps, line);)
    {
        std::istringstream fields(line);
        std::string range, perms, offset, dev, inode, path;
        fields >> range >> perms >> offset >> dev >> inode;
        std::getline(fields >> std::ws, path);
        if ((perms.size() < 3) || (perms[2] != 'x') || path.empty() || (path[0] != '/'))
        {
            continue;
        }

        if ((path == "/memfd:JITCode:QtQml (deleted)") || (path == "/memfd:JITCode:QtQml"))
        {
            continue;
        }

        if (!system_code(path, dev, inode, exe))
        {
            return "has code loaded from " + path;
        }
    }

    // Nothing to read at all (gone, or not dumpable): nothing was checked
    if (env.empty() && maps.str().empty())
    {
        return "can't be looked at";
    }

    return "";
}

namespace
{
// "Uid:\t1000\t1000\t1000\t1000" → its four numbers
bool status_ids(const std::string& status, const char* key, long out[4])
{
    const std::string want = std::string("\n") + key + ":";
    const size_t at = status.find(want);
    if (at == std::string::npos)
    {
        return false;
    }

    std::istringstream fields(status.substr(at + want.size(), 64));
    for (int i = 0; i < 4; ++i)
    {
        if (!(fields >> out[i]))
        {
            return false;
        }
    }

    return true;
}

// The pid a pidfd refers to now (its fdinfo's "Pid:"), -1 once it ended
long pidfd_pid(int pidfd)
{
    const std::string info = read_file("/proc/self/fdinfo/" + std::to_string(pidfd), 4096);
    const size_t at = info.find("\nPid:");
    if (at == std::string::npos)
    {
        return -1;
    }

    return std::strtol(info.c_str() + at + 5, nullptr, 10);
}

const char* program_name(protected_program program)
{
    return program == protected_program::shell ? "zirah-shell" : "zirah-lock";
}
}

bool protected_group(protected_program program, gid_t* gid)
{
    // getgrnam_r: the gate runs inside the compositor, other threads may look groups up too
    struct group entry, *found = nullptr;
    char buffer[4096];
    if ((getgrnam_r(program_name(program), &entry, buffer, sizeof(buffer), &found) != 0) || !found)
    {
        return false;
    }

    *gid = found->gr_gid;
    return true;
}

bool is_protected(pid_t pid, int pidfd, protected_program program, uid_t uid)
{
    gid_t group;
    if ((pid <= 0) || !protected_group(program, &group))
    {
        return false;
    }

    int own = -1;
    if (pidfd < 0)
    {
        own = static_cast<int>(syscall(SYS_pidfd_open, pid, 0));
        if (own < 0)
        {
            return false;
        }

        pidfd = own;
    }

    bool ok = pidfd_pid(pidfd) == pid;
    if (ok)
    {
        const std::string status = "\n" + read_file(proc(pid) + "/status", 16384);
        long uids[4], gids[4];
        const std::string name_line = std::string("\nName:\t") + program_name(program) + "\n";
        ok = status_ids(status, "Uid", uids) && status_ids(status, "Gid", gids)
            && (status.find(name_line) != std::string::npos);
        // real, effective, saved: all the person's; the group effective or saved
        ok = ok && (uids[0] == static_cast<long>(uid)) && (uids[1] == static_cast<long>(uid))
            && (uids[2] == static_cast<long>(uid))
            && ((gids[1] == static_cast<long>(group)) || (gids[2] == static_cast<long>(group)));
        // Still the same process once that was read
        ok = ok && (pidfd_pid(pidfd) == pid);
    }

    if (own >= 0)
    {
        close(own);
    }

    return ok;
}

bool peer_is_protected(int socket, protected_program program)
{
    struct ucred cred{};
    socklen_t len = sizeof(cred);
    if (getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0)
    {
        return false;
    }

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77
#endif
    int pidfd = -1;
    len = sizeof(pidfd);
    if (getsockopt(socket, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &len) != 0)
    {
        pidfd = -1;
    }

    const bool ok = is_protected(cred.pid, pidfd, program, cred.uid);
    if (pidfd >= 0)
    {
        close(pidfd);
    }

    return ok;
}

bool peer_held_group(int socket, protected_program program)
{
    struct ucred cred{};
    socklen_t len = sizeof(cred);
    gid_t group;
    if ((getsockopt(socket, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) || !protected_group(program, &group))
    {
        return false;
    }

    return (cred.gid == group) && (cred.uid == getuid()) && peer_is_protected(socket, program);
}

bool hold_group(protected_program program, bool on)
{
    // The kernel's own answer: in the shell and the lock screen getresgid()
    // is keptgroup.cpp's, which leaves out the kept group
    gid_t group, real, effective, saved;
    if (!protected_group(program, &group) || (syscall(SYS_getresgid, &real, &effective, &saved) != 0) || (saved != group))
    {
        return false;
    }

    // This thread's only (the kernel's call: glibc's setresgid changes every
    // thread's, and one forking meanwhile would hand the group on). The
    // socket made meanwhile is the group's: SO_PEERCRED keeps the creds of
    // the thread that connects
    const gid_t keep = static_cast<gid_t>(-1);
    const gid_t want = on ? group : real;
    if (syscall(SYS_setresgid, keep, want, keep) != 0)
    {
        return false;
    }

    return (syscall(SYS_getresgid, &real, &effective, &saved) == 0) && (effective == want);
}
}
