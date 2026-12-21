// zirah-users-helper: the things about accounts that need root, for
// Control Panel › Users. Run only through pkexec (polkit actions in
// org.zirah.users.policy):
//
//   zirah-users-helper add NAME FULLNAME admin|standard   (the password on standard input)
//   zirah-users-helper remove NAME keep|delete
//   zirah-users-helper admin NAME on|off
//   zirah-users-helper autologin NAME on|off              (your own account only; never at Strict)
//   zirah-users-helper picture NAME FILE                  (your own account only; a PNG)
//   zirah-users-helper autologin-clear                     (root only: the security service at Strict)
//
// Adding, removing and changing administrators ask for an administrator's
// password; a picture asks for none. Nobody can remove their own account or
// the last administrator, or stop the last administrator being one. Removing
// with "keep" moves the home folder to /home/.removed/NAME, closed to
// everyone; adding the same name again gives it back.
// Exit codes: 0 fine, 2 wrong use, 3 refused (the reason is printed), 4 a
// system tool failed (its last words are printed).
#include "helperutil.h"

#include <dirent.h>

#include <algorithm>
#include <regex>
#include <set>

using namespace helper;

namespace {
const char *kPictures = "/var/lib/zirah/users";
const char *kRemoved = "/home/.removed";
const char *kGreetd = "/etc/greetd/config.toml";
const char *kSecurityState = "/var/lib/zirah-security/state.json";

bool validName(const std::string &n) { return std::regex_match(n, std::regex("^[a-z][a-z0-9_-]{0,30}$")); }

// A person's account (uid 1000 and up, a home in /home), not the system's
const passwd *person(const std::string &name)
{
    const passwd *pw = getpwnam(name.c_str());
    if (!pw || pw->pw_uid < 1000 || pw->pw_uid >= 60000) return nullptr;
    return pw;
}

std::set<std::string> administrators()
{
    std::set<std::string> out;
    if (const group *g = getgrnam("sudo")) {
        for (char **m = g->gr_mem; m && *m; ++m) out.insert(*m);
        setpwent();
        while (const passwd *pw = getpwent()) if (pw->pw_gid == g->gr_gid) out.insert(pw->pw_name);
        endpwent();
    }
    // Only people count (root is an administrator of a different kind)
    for (auto it = out.begin(); it != out.end();) it = person(*it) ? std::next(it) : out.erase(it);
    return out;
}

std::string lastWords(const std::string &out)
{
    std::string s = trim(out);
    const size_t nl = s.rfind('\n');
    return nl == std::string::npos ? s : s.substr(nl + 1);
}

bool callerIs(const std::string &name)
{
    const passwd *pw = getpwnam(name.c_str());
    return pw && pw->pw_uid == caller();
}

// greetd's config without an [initial_session] block, then with NAME's if given
bool writeAutoLogin(const std::string &name)
{
    const std::string cfg = readFile(kGreetd);
    std::vector<std::string> lines;
    for (size_t pos = 0; pos < cfg.size();) {
        size_t nl = cfg.find('\n', pos);
        if (nl == std::string::npos) nl = cfg.size();
        lines.push_back(cfg.substr(pos, nl - pos));
        pos = nl + 1;
    }
    // Drop the old block (and the comment line written above it)
    std::string out;
    bool skipping = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string t = trim(lines[i]);
        if (!t.empty() && t[0] == '[') skipping = t == "[initial_session]";
        if (skipping) continue;
        if (t.rfind("# Logs in by itself", 0) == 0) continue;
        out += lines[i] + "\n";
    }
    while (out.size() > 1 && out[out.size() - 1] == '\n' && out[out.size() - 2] == '\n') out.pop_back();
    if (!name.empty())
        out += "\n# Logs in by itself (Control Panel › Users › Log in by itself)\n[initial_session]\ncommand = \"zirah-session\"\nuser = \"" + name + "\"\n";
    return writeFile(kGreetd, out, 0644);
}

std::string autoLoginUser()
{
    const std::string cfg = readFile(kGreetd);
    const size_t s = cfg.find("[initial_session]");
    if (s == std::string::npos) return {};
    const size_t u = cfg.find("user = \"", s);
    if (u == std::string::npos) return {};
    const size_t e = cfg.find('"', u + 8);
    return e == std::string::npos ? std::string() : cfg.substr(u + 8, e - u - 8);
}

bool strict()
{
    const std::string s = readFile(kSecurityState);
    return std::regex_search(s, std::regex("\"level\"\\s*:\\s*\"strict\""));
}

int add(const std::string &name, const std::string &fullName, bool admin)
{
    if (!validName(name)) return refuse("That account name can’t be used.", 2);
    if (getpwnam(name.c_str()) || getgrnam(name.c_str())) return refuse("“" + name + "” is already taken.");
    if (fullName.size() > 64 || fullName.find_first_of(":,\n\\") != std::string::npos) return refuse("That name can’t be used.", 2);
    std::string password;
    char buf[1024];
    const ssize_t n = read(STDIN_FILENO, buf, sizeof buf - 1);
    if (n > 0) password.assign(buf, size_t(n));
    if (const size_t nl = password.find('\n'); nl != std::string::npos) password.resize(nl);
    if (password.empty()) return refuse("A password is needed.", 2);

    // The same groups every account gets (adduser.conf's EXTRA_GROUPS), that exist here.
    // Never "input": its members can read every keyboard, other people's too.
    std::string groups;
    for (const char *g : {"audio", "video", "render", "netdev", "bluetooth"})
        if (getgrnam(g)) groups += std::string(groups.empty() ? "" : ",") + g;
    // Administrators also add printers (CUPS lets the lpadmin group do that)
    if (admin) groups += std::string(groups.empty() ? "" : ",") + "sudo";
    if (admin && getgrnam("lpadmin")) groups += ",lpadmin";

    // Kept files from before come back
    const std::string kept = std::string(kRemoved) + "/" + name;
    struct stat st{}, home{};
    const bool restore = lstat(kept.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && lstat(("/home/" + name).c_str(), &home) != 0;
    std::vector<std::string> args{"/usr/sbin/useradd", restore ? "--no-create-home" : "--create-home", "--home-dir", "/home/" + name,
                                  "--shell", "/bin/zsh", "--comment", fullName.empty() ? name : fullName};
    if (!groups.empty()) { args.push_back("--groups"); args.push_back(groups); }
    args.push_back(name);
    Result r = run(args);
    if (r.status != 0) return refuse(lastWords(r.out), 4);
    // The password through standard input, never a command line
    r = run({"/usr/sbin/chpasswd"}, name + ":" + password + "\n");
    std::fill(password.begin(), password.end(), '\0');
    if (r.status != 0) {
        run({"/usr/sbin/userdel", "--remove", name});
        return refuse("The password wasn’t accepted: " + lastWords(r.out), 4);
    }
    if (restore) {
        const passwd *pw = getpwnam(name.c_str());
        if (pw && rename(kept.c_str(), ("/home/" + name).c_str()) == 0)
            run({"/usr/bin/chown", "-R", "--no-dereference", std::to_string(pw->pw_uid) + ":" + std::to_string(pw->pw_gid), "/home/" + name});
    }
    return 0;
}

int remove(const std::string &name, bool keep)
{
    const passwd *pw = person(name);
    if (!pw) return refuse("There’s no account called “" + name + "”.", 2);
    // Copied at once: every later getpw* call (administrators() walks them
    // all) reuses the same buffer, and would leave someone else's home here
    const std::string home = pw->pw_dir;
    const uid_t uid = pw->pw_uid;
    if (uid == caller()) return refuse("You can’t remove your own account.");
    const std::set<std::string> admins = administrators();
    if (admins.count(name) && admins.size() <= 1) return refuse("That’s the last administrator. Make someone else an administrator first.");
    // Only ever their own folder, by name: /home/NAME, owned by them
    struct stat hs{};
    const bool ownHome = home == "/home/" + name && lstat(home.c_str(), &hs) == 0 && S_ISDIR(hs.st_mode) && hs.st_uid == uid;
    // Logged in now: that ends first
    run({"/usr/bin/loginctl", "terminate-user", name});
    run({"/usr/bin/pkill", "-KILL", "-U", std::to_string(uid)});
    if (keep && !ownHome) return refuse("Their folder isn’t /home/" + name + ", so nothing was removed.");
    if (keep) {
        mkdir(kRemoved, 0700);
        chmod(kRemoved, 0700);
        const std::string kept = std::string(kRemoved) + "/" + name;
        run({"/usr/bin/rm", "-rf", "--one-file-system", kept});
        if (rename(home.c_str(), kept.c_str()) != 0) return refuse("Their files couldn’t be kept, so nothing was removed.", 4);
    }
    // Deleting removes their folder only when it really is theirs
    Result r = run(keep || !ownHome ? std::vector<std::string>{"/usr/sbin/userdel", "--force", name}
                                    : std::vector<std::string>{"/usr/sbin/userdel", "--force", "--remove", name});
    // 12: the home folder couldn't be removed (already gone when kept)
    if (r.status != 0 && r.status != 12) return refuse(lastWords(r.out), 4);
    unlink((std::string(kPictures) + "/" + name + ".png").c_str());
    if (autoLoginUser() == name) writeAutoLogin({});
    return 0;
}

int setAdmin(const std::string &name, bool on)
{
    if (!person(name)) return refuse("There’s no account called “" + name + "”.", 2);
    const std::set<std::string> admins = administrators();
    if (!on && admins.count(name) && admins.size() <= 1) return refuse("That’s the last administrator. Make someone else an administrator first.");
    Result r = run({"/usr/bin/gpasswd", on ? "--add" : "--delete", name, "sudo"});
    if (r.status != 0 && on) return refuse(lastWords(r.out), 4);
    if (getgrnam("lpadmin")) run({"/usr/bin/gpasswd", on ? "--add" : "--delete", name, "lpadmin"});
    return 0;
}

int autoLogin(const std::string &name, bool on)
{
    if (!person(name) || !callerIs(name)) return refuse("Only your own account can log in by itself.");
    if (on && strict()) return refuse("Strict keeps logging in by itself off. Choose Standard in Security Center first.");
    if (on && !writeAutoLogin(name)) return refuse("The login screen’s settings couldn’t be written.", 4);
    if (!on && autoLoginUser() == name && !writeAutoLogin({})) return refuse("The login screen’s settings couldn’t be written.", 4);
    return 0;
}

int picture(const std::string &name, const std::string &file)
{
    if (!person(name) || !callerIs(name)) return refuse("You can change only your own picture.");
    const int fd = openAsCaller(file);
    if (fd < 0) return refuse("That picture can’t be opened.");
    std::string data;
    char buf[65536];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0 && data.size() <= (2u << 20)) data.append(buf, size_t(n));
    close(fd);
    // Control Panel made it a 256 px PNG; anything else isn't taken
    static const std::string png("\x89PNG\r\n\x1a\n", 8);
    if (data.size() > (2u << 20) || data.compare(0, 8, png) != 0) return refuse("That picture can’t be used.");
    mkdir("/var/lib/zirah", 0755);
    mkdir(kPictures, 0755);
    if (!writeFile(std::string(kPictures) + "/" + name + ".png", data, 0644)) return refuse("The picture couldn’t be saved.", 4);
    return 0;
}
}   // namespace

int main(int argc, char **argv)
{
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() == 4 && a[0] == "add" && (a[3] == "admin" || a[3] == "standard")) return add(a[1], a[2], a[3] == "admin");
    if (a.size() == 3 && a[0] == "remove" && (a[2] == "keep" || a[2] == "delete")) return remove(a[1], a[2] == "keep");
    if (a.size() == 3 && a[0] == "admin" && (a[2] == "on" || a[2] == "off")) return setAdmin(a[1], a[2] == "on");
    if (a.size() == 3 && a[0] == "autologin" && (a[2] == "on" || a[2] == "off")) return autoLogin(a[1], a[2] == "on");
    if (a.size() == 3 && a[0] == "picture") return picture(a[1], a[2]);
    if (a.size() == 1 && a[0] == "autologin-clear") {
        if (getuid() != 0 || std::getenv("PKEXEC_UID")) return refuse("Only the system does that.", 2);
        return writeAutoLogin({}) ? 0 : 4;
    }
    return refuse("usage: zirah-users-helper add|remove|admin|autologin|picture …", 2);
}
