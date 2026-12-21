#include "trust.hpp"

#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <grp.h>
#include <map>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>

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

// A real block device mounted at /usr now (the covered ones too)
bool usr_block_device(dev_t dev)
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
        if ((mountpoint == "/usr") && (sscanf(majmin.c_str(), "%u:%u", &maj, &min) == 2) && (makedev(maj, min) == dev))
        {
            return true;
        }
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
}

bool system_code(const std::string& path, const std::string& device, const std::string& exe)
{
    if ((path.rfind("/usr/", 0) == 0) || (path == exe))
    {
        return true;
    }

    unsigned maj = 0, min = 0;
    if (sscanf(device.c_str(), "%x:%x", &maj, &min) != 2)
    {
        return false;
    }

    const dev_t dev = makedev(maj, min);
    return (major(dev) == 0) && (pinned().count(dev) > 0);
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
    const bool trusted_device = (major(have.st_dev) == 0) ? (pinned().count(have.st_dev) > 0) : usr_block_device(have.st_dev);
    return trusted_device && S_ISREG(want.st_mode) && S_ISREG(have.st_mode) && (want.st_ino == have.st_ino) &&
           (want.st_size == have.st_size) && (want.st_mtim.tv_sec == have.st_mtim.tv_sec) &&
           (want.st_mtim.tv_nsec == have.st_mtim.tv_nsec);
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

        if (!system_code(path, dev, exe))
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
}
