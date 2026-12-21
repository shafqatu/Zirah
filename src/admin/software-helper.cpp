// zirah-software-helper: the one thing about apps that needs root, kept
// small enough to read in one sitting.
//
//   zirah-software-helper plan PACKAGE            (anyone) what removing it would take away
//   zirah-software-helper remove PACKAGE          (root, through pkexec) take it away
//
// Packages are never installed into Zirah's own system any more (it is
// sealed: /usr is read-only on installed computers). Debian packages, RPM
// packages and single-file apps go into the person's own Linux box
// (src/lockers/appsbox.cpp), which needs no root. What is left here is
// taking away a Debian package that an older development image installed
// into the system.
//
// "remove" runs only through pkexec, which asks for an administrator's
// password first (polkit action org.zirah.software.remove, see
// org.zirah.software.policy). It works from dpkg's own records: Zirah is a
// sealed system without apt, so the helper works out itself what goes with a
// package:
//   - packages that need it (they would break without it), and
//   - packages only it needed (its libraries), found by following its
//     dependencies and keeping anything something else still needs.
// It refuses anything that came with Zirah (the list the image build wrote to
// /usr/share/zirah/base-packages), and anything essential, protected,
// required or important, so neither the desktop nor its libraries can be
// taken away by mistake. "plan" and "remove" use the same code, so the dialog
// shows exactly what will go.
//
// plan prints one line per package: NAME <tab> VERSION <tab> KiB <tab> ROLE,
// ROLE being app, needs-it or only-it. Exit codes: 0 fine, 2 wrong use,
// 3 refused (the reason is printed), 4 dpkg failed (its last words are printed).
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <functional>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "debversion.h"

namespace
{
const char *kBaseList = "/usr/share/zirah/base-packages";

struct Result
{
    int status = -1;
    std::string out;
};

// Runs a program (no shell) with a fixed, minimal environment, and returns
// its exit status and everything it printed.
Result run(const std::vector<std::string> &argv, bool mergeErrors = true)
{
    Result r;
    int fds[2];
    if (pipe(fds) != 0) return r;
    const pid_t pid = fork();
    if (pid < 0) return r;
    if (pid == 0) {
        dup2(fds[1], STDOUT_FILENO);
        if (mergeErrors) dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        std::vector<char *> args;
        for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        char *env[] = {const_cast<char *>("PATH=/usr/sbin:/usr/bin:/sbin:/bin"),
                       const_cast<char *>("DEBIAN_FRONTEND=noninteractive"),
                       const_cast<char *>("LC_ALL=C.UTF-8"), nullptr};
        execve(args[0], args.data(), env);
        _exit(127);
    }
    close(fds[1]);
    char buf[4096];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof buf)) > 0) r.out.append(buf, size_t(n));
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    r.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}

std::vector<std::string> split(const std::string &s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    std::istringstream in(s);
    while (std::getline(in, cur, sep)) out.push_back(cur);
    if (!s.empty() && s.back() == sep) out.emplace_back();
    return out;
}

std::string trim(const std::string &s)
{
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// "libfoo1:any (>= 2.0)" -> "libfoo1"
std::string bareName(const std::string &token)
{
    std::string n = trim(token);
    n = n.substr(0, n.find_first_of(" ("));
    const auto colon = n.find(':');
    if (colon != std::string::npos) n.resize(colon);
    return n;
}

std::string lastLines(const std::string &text, int count)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l))
        if (!l.empty()) lines.push_back(l);
    std::string out;
    for (size_t i = lines.size() > size_t(count) ? lines.size() - size_t(count) : 0; i < lines.size(); ++i) out += lines[i] + "\n";
    return out;
}

// ---- what dpkg knows ---------------------------------------------------------------
struct Package
{
    std::string version, priority;
    long kib = 0;
    bool essential = false, protectedPkg = false;
    std::vector<std::vector<std::string>> needs;   // each clause: alternatives
    std::vector<std::string> deps;                 // every name it depends on
};

struct System
{
    std::map<std::string, Package> installed;
    std::map<std::string, std::set<std::string>> providers;   // name or virtual name -> installed packages
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> versions;   // name -> (package, version it gives)
    std::set<std::string> base;

    bool load()
    {
        const Result r = run({"/usr/bin/dpkg-query", "-W", "-f",
                              "${db:Status-Abbrev}\t${Package}\t${Version}\t${Installed-Size}\t${Essential}\t${Priority}\t"
                              "${Protected}\t${Provides}\t${Depends}\t${Pre-Depends}\n"},
                             false);
        if (r.status != 0) return false;
        std::istringstream lines(r.out);
        std::string line;
        while (std::getline(lines, line)) {
            const std::vector<std::string> f = split(line, '\t');
            if (f.size() < 10 || f[0].substr(0, 2) != "ii") continue;
            Package &p = installed[f[1]];   // several architectures of one package merge
            p.version = f[2];
            p.kib += std::atol(f[3].c_str());
            p.essential = p.essential || f[4] == "yes";
            p.priority = f[5];
            p.protectedPkg = p.protectedPkg || f[6] == "yes";
            providers[f[1]].insert(f[1]);
            versions[f[1]].push_back({f[1], f[2]});
            for (const std::string &v : split(f[7], ','))
                if (!bareName(v).empty()) providers[bareName(v)].insert(f[1]);
            for (const auto &clause : zirah::deb::parseRelations(f[7]))
                for (const auto &rel : clause) versions[rel.name].push_back({f[1], rel.version});
            for (const std::string &field : {f[8], f[9]})
                for (const std::string &clause : split(field, ',')) {
                    std::vector<std::string> alts;
                    for (const std::string &a : split(clause, '|'))
                        if (!bareName(a).empty()) alts.push_back(bareName(a));
                    if (alts.empty()) continue;
                    p.needs.push_back(alts);
                    p.deps.insert(p.deps.end(), alts.begin(), alts.end());
                }
        }
        std::ifstream in(kBaseList);
        while (std::getline(in, line))
            if (!bareName(line).empty()) base.insert(bareName(line));
        return true;
    }

    // Is this clause still met by something outside `gone`?
    bool metWithout(const std::vector<std::string> &clause, const std::set<std::string> &gone) const
    {
        for (const std::string &alt : clause) {
            const auto it = providers.find(alt);
            if (it == providers.end()) continue;
            for (const std::string &p : it->second)
                if (!gone.count(p)) return true;
        }
        return false;
    }

    // Does the clause name anything in `set`?
    bool touches(const std::vector<std::string> &clause, const std::set<std::string> &set) const
    {
        for (const std::string &alt : clause) {
            const auto it = providers.find(alt);
            if (it == providers.end()) continue;
            for (const std::string &p : it->second)
                if (set.count(p)) return true;
        }
        return false;
    }

    std::string whyNot(const std::string &name) const
    {
        const auto it = installed.find(name);
        if (base.count(name)) return name + " is part of Zirah";
        if (it == installed.end()) return {};
        const Package &p = it->second;
        if (p.essential || p.protectedPkg || p.priority == "required" || p.priority == "important")
            return name + " is needed by the system";
        return {};
    }
};

struct Plan
{
    std::vector<std::pair<std::string, std::string>> packages;   // name, role (app, needs-it, only-it)
    std::string refusal;
};

Plan plan(const System &sys, const std::string &target)
{
    Plan out;
    if (!sys.installed.count(target)) { out.refusal = target + " isn't installed."; return out; }
    if (sys.base.empty()) { out.refusal = "Zirah's list of its own packages is missing, so nothing is removed."; return out; }
    if (!sys.whyNot(target).empty()) { out.refusal = sys.whyNot(target) + "."; return out; }

    std::set<std::string> gone{target};
    std::map<std::string, std::string> role{{target, "app"}};
    // Packages that need what goes, until nothing more breaks
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto &[name, p] : sys.installed) {
            if (gone.count(name)) continue;
            for (const auto &clause : p.needs) {
                if (sys.touches(clause, gone) && !sys.metWithout(clause, gone)) {
                    gone.insert(name);
                    role[name] = "needs-it";
                    changed = true;
                    break;
                }
            }
        }
    }
    // Then what only those needed: followed from their dependencies, kept
    // whenever anything staying still needs it
    for (bool changed = true; changed;) {
        changed = false;
        std::set<std::string> candidates;
        for (const std::string &g : gone)
            for (const std::string &d : sys.installed.at(g).deps) {
                const auto it = sys.providers.find(d);
                if (it == sys.providers.end()) continue;
                for (const std::string &c : it->second)
                    if (!gone.count(c)) candidates.insert(c);
            }
        for (const std::string &c : candidates) {
            if (sys.base.count(c) || !sys.whyNot(c).empty()) continue;   // those stay
            std::set<std::string> without = gone;
            without.insert(c);
            bool needed = false;
            for (const auto &[name, p] : sys.installed) {
                if (without.count(name)) continue;
                for (const auto &clause : p.needs)
                    if (sys.touches(clause, {c}) && !sys.metWithout(clause, without)) { needed = true; break; }
                if (needed) break;
            }
            if (!needed) {
                gone.insert(c);
                role[c] = "only-it";
                changed = true;
            }
        }
    }
    for (const std::string &g : gone) {
        const std::string why = sys.whyNot(g);
        if (!why.empty()) {
            out.refusal = "Removing " + target + " would also remove " + g + ", and " + why + ".";
            return out;
        }
    }
    out.packages.push_back({target, "app"});
    for (const std::string &g : gone)
        if (g != target) out.packages.push_back({g, role[g]});
    return out;
}

int refuse(const std::string &why)
{
    std::printf("%s\n", why.c_str());
    return 3;
}

}   // namespace

int main(int argc, char **argv)
{
    if (argc != 3 || (std::strcmp(argv[1], "remove") != 0 && std::strcmp(argv[1], "plan") != 0)) {
        std::fprintf(stderr, "usage: zirah-software-helper plan|remove PACKAGE\n");
        return 2;
    }
    const bool remove = std::strcmp(argv[1], "remove") == 0;
    if (remove && geteuid() != 0) {
        std::fprintf(stderr, "zirah-software-helper: run it through pkexec\n");
        return 2;
    }
    const std::string package = argv[2];
    static const std::regex name("^[a-z0-9][a-z0-9+.-]{1,99}$");
    if (!std::regex_match(package, name)) return refuse("That isn't a package name.");

    System sys;
    if (!sys.load()) return refuse("dpkg's records can't be read.");
    const Plan p = plan(sys, package);
    if (!p.refusal.empty()) return refuse(p.refusal);

    if (!remove) {
        for (const auto &[n, role] : p.packages) {
            const Package &pkg = sys.installed.at(n);
            std::printf("%s\t%s\t%ld\t%s\n", n.c_str(), pkg.version.c_str(), pkg.kib, role.c_str());
        }
        return 0;
    }

    const char *who = std::getenv("PKEXEC_UID");
    std::fprintf(stderr, "zirah-software-helper: removing %s (%zu packages) for uid %s\n", package.c_str(), p.packages.size(),
                 who ? who : "?");
    std::vector<std::string> args{"/usr/bin/dpkg", "--remove"};
    for (const auto &entry : p.packages) args.push_back(entry.first);
    const Result done = run(args);
    if (done.status != 0) {
        std::printf("%s", lastLines(done.out, 4).c_str());
        return 4;
    }
    for (const auto &[n, role] : p.packages) std::printf("removed %s\n", n.c_str());
    return 0;
}
