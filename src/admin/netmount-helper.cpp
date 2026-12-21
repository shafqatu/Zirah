// zirah-netmount-helper: opens a Windows/Samba shared folder (SMB) as a
// folder, for Files > Network, run through pkexec (the person at the computer
// needs no password for it, as with plugging in a stick).
//
//   zirah-netmount-helper mount SERVER SHARE NAME     (stdin: user, password, domain; a line each)
//   zirah-netmount-helper unmount NAME
//
// It mounts //SERVER/SHARE at /run/zirah-net/UID/NAME for the person who
// asked (PKEXEC_UID) and nobody else: SMB 3 or later only (never the old
// SMB 1), nothing on it can run (noexec, nosuid, nodev), owned by them,
// readable by nobody else. Every argument is checked character by
// character; the user name and password go in a root-only credentials file,
// never in mount options (where a comma could add options of its own).
#include "helperutil.h"

#include <sys/mount.h>
#include <sys/stat.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <string>

namespace {

const char *kBase = "/run/zirah-net";

bool hostOk(const std::string &s)
{
    if (s.empty() || s.size() > 253) return false;
    for (const unsigned char c : s)
        if (!(std::isalnum(c) || c == '.' || c == '-' || c == ':' || c == '_')) return false;   // names, IPv4, IPv6
    return s.front() != '-' && s.front() != '.';
}

bool shareOk(const std::string &s)
{
    if (s.empty() || s.size() > 80 || s == "." || s == "..") return false;
    for (const unsigned char c : s)
        if (c < 0x20 || c == 0x7f || c == '/' || c == '\\' || c == ',') return false;
    return s.front() != '-';
}

bool nameOk(const std::string &s)
{
    if (s.empty() || s.size() > 64 || s.front() == '.' || s.front() == '-') return false;
    for (const unsigned char c : s)
        if (!(std::isalnum(c) || c == '.' || c == '-' || c == '_')) return false;
    return true;
}

bool credentialOk(const std::string &s, bool password)
{
    if (s.size() > 256) return false;
    for (const unsigned char c : s)
        if (c < 0x20 || (!password && (c == ',' || c == '='))) return false;
    return true;
}

// /run/zirah-net/UID, root's (so nobody can swap a mount point for a link)
std::string userDir(uid_t uid)
{
    mkdir(kBase, 0755);
    const std::string dir = std::string(kBase) + "/" + std::to_string(uid);
    mkdir(dir.c_str(), 0755);
    struct stat st;
    if (lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != 0) return {};
    return dir;
}

std::string readLine()
{
    std::string line;
    int c;
    while ((c = std::getchar()) != EOF && c != '\n') {
        line.push_back(char(c));
        if (line.size() > 300) break;
    }
    return line;
}

int mountShare(const std::string &server, const std::string &share, const std::string &name)
{
    const uid_t uid = helper::caller();
    const passwd *pw = getpwuid(uid);
    if (uid == uid_t(-1) || !pw) return helper::refuse("Unknown person.");
    if (!hostOk(server) || !shareOk(share) || !nameOk(name)) return helper::refuse("That address can't be used.");
    const std::string user = readLine(), password = readLine(), domain = readLine();
    if (!credentialOk(user, false) || !credentialOk(domain, false) || !credentialOk(password, true))
        return helper::refuse("That user name can't be used.");
    const std::string dir = userDir(uid);
    if (dir.empty()) return helper::refuse("The folder for shares can't be made.");
    const std::string point = dir + "/" + name;
    if (mkdir(point.c_str(), 0700) != 0 && errno != EEXIST) return helper::refuse("The folder for the share can't be made.");
    struct stat st;
    if (lstat(point.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != 0) return helper::refuse("The folder for the share isn't right.");

    // The credentials: a root-only file, gone once mounted
    char creds[] = "/run/zirah-net/.creds-XXXXXX";
    const int fd = mkstemp(creds);
    if (fd < 0) return helper::refuse("Couldn't keep the password for a moment.");
    fchmod(fd, 0600);
    std::string text = "username=" + (user.empty() ? std::string("guest") : user) + "\npassword=" + password + "\n";
    if (!domain.empty()) text += "domain=" + domain + "\n";
    const bool written = write(fd, text.data(), text.size()) == ssize_t(text.size());
    close(fd);
    if (!written) { unlink(creds); return helper::refuse("Couldn't keep the password for a moment."); }

    const std::string options = std::string("credentials=") + creds + ",uid=" + std::to_string(uid) + ",gid=" + std::to_string(pw->pw_gid)
        + ",forceuid,forcegid,file_mode=0600,dir_mode=0700,nosuid,nodev,noexec,vers=3" + (user.empty() ? ",guest" : "");
    const helper::Result r = helper::run({"/usr/sbin/mount.cifs", "//" + server + "/" + share, point, "-o", options});
    unlink(creds);
    if (r.status != 0) {
        rmdir(point.c_str());
        std::fprintf(stderr, "%s", r.out.c_str());
        return 4;
    }
    std::printf("%s\n", point.c_str());
    return 0;
}

int unmountShare(const std::string &name)
{
    const uid_t uid = helper::caller();
    if (uid == uid_t(-1) || !nameOk(name)) return helper::refuse("That share can't be closed.");
    const std::string point = std::string(kBase) + "/" + std::to_string(uid) + "/" + name;
    if (umount2(point.c_str(), UMOUNT_NOFOLLOW) != 0 && errno != EINVAL) {
        if (errno == EBUSY) return helper::refuse("An app is still using it.");
        return helper::refuse("It couldn't be closed.");
    }
    rmdir(point.c_str());
    return 0;
}
}

int main(int argc, char **argv)
{
    if (argc == 5 && std::string(argv[1]) == "mount") return mountShare(argv[2], argv[3], argv[4]);
    if (argc == 3 && std::string(argv[1]) == "unmount") return unmountShare(argv[2]);
    return helper::refuse("Usage: zirah-netmount-helper mount SERVER SHARE NAME | unmount NAME", 2);
}
