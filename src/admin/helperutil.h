#pragma once
// Small pieces the root helpers share: running a program without a shell,
// who asked (pkexec's PKEXEC_UID), opening a file with that person's rights,
// and writing a file whole or not at all.
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace helper {

struct Result
{
    int status = -1;
    std::string out;
};

// Runs a program (no shell) with a fixed, minimal environment; input goes to
// its standard input
inline Result run(const std::vector<std::string> &argv, const std::string &input = {})
{
    Result r;
    int out[2], in[2];
    if (pipe(out) != 0) return r;
    if (pipe(in) != 0) { close(out[0]); close(out[1]); return r; }
    const pid_t pid = fork();
    if (pid < 0) return r;
    if (pid == 0) {
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(out[1], STDERR_FILENO);
        close(in[0]); close(in[1]); close(out[0]); close(out[1]);
        std::vector<char *> args;
        for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        char *env[] = {const_cast<char *>("PATH=/usr/sbin:/usr/bin:/sbin:/bin"), const_cast<char *>("LC_ALL=C.UTF-8"), nullptr};
        execve(args[0], args.data(), env);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    if (!input.empty()) { ssize_t w = write(in[1], input.data(), input.size()); (void)w; }
    close(in[1]);
    char buf[4096];
    ssize_t n;
    while ((n = read(out[0], buf, sizeof buf)) > 0) r.out.append(buf, size_t(n));
    close(out[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    r.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}

// Who asked: pkexec's PKEXEC_UID, else whoever runs it
inline uid_t caller()
{
    if (const char *who = std::getenv("PKEXEC_UID")) {
        char *end = nullptr;
        const long v = std::strtol(who, &end, 10);
        if (end && !*end && v >= 0) return uid_t(v);
        return uid_t(-1);
    }
    return getuid();
}

// Says why in plain words (Control Panel shows the last line) and gives up
inline int refuse(const std::string &why, int code = 3)
{
    std::fprintf(stderr, "%s\n", why.c_str());
    return code;
}

// Opens a file with the rights of the person who asked, so a helper never
// reads anything for them that they couldn't read themselves
inline int openAsCaller(const std::string &path)
{
    const uid_t uid = caller();
    const passwd *pw = getpwuid(uid);
    if (!pw) return -1;
    gid_t saved[256];
    const int savedCount = getgroups(256, saved);
    if (savedCount < 0) return -1;
    gid_t groups[256];
    int count = 256;
    if (getgrouplist(pw->pw_name, pw->pw_gid, groups, &count) < 0) { groups[0] = pw->pw_gid; count = 1; }
    if (setgroups(size_t(count), groups) != 0 || setegid(pw->pw_gid) != 0 || seteuid(uid) != 0) {
        if (seteuid(0) != 0 || setegid(0) != 0 || setgroups(size_t(savedCount), saved) != 0) _exit(5);
        return -1;
    }
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK | O_NOFOLLOW);
    if (seteuid(0) != 0 || setegid(0) != 0 || setgroups(size_t(savedCount), saved) != 0) _exit(5);
    return fd;
}

inline std::string readFile(const std::string &path, size_t limit = 1 << 20)
{
    std::string s;
    FILE *f = std::fopen(path.c_str(), "re");
    if (!f) return s;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && s.size() < limit) s.append(buf, n);
    std::fclose(f);
    return s;
}

// Whole or not at all: a temporary file beside it, then rename
inline bool writeFile(const std::string &path, const std::string &data, mode_t mode = 0644)
{
    const std::string tmp = path + ".zirah-new";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, mode);
    if (fd < 0) return false;
    bool ok = write(fd, data.data(), data.size()) == ssize_t(data.size());
    ok = fchmod(fd, mode) == 0 && ok;
    ok = fsync(fd) == 0 && ok;
    close(fd);
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

inline bool writeSys(const std::string &path, const std::string &value)
{
    const int fd = open(path.c_str(), O_WRONLY | O_TRUNC | O_CLOEXEC);   // (as "echo … >" does; it's the tests' plain files that need it)
    if (fd < 0) return false;
    const bool ok = write(fd, value.data(), value.size()) == ssize_t(value.size());
    close(fd);
    return ok;
}

inline std::string trim(std::string s)
{
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

}   // namespace helper
