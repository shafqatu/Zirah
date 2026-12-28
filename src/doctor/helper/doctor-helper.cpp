// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-doctor-helper: the few system changes Zirah Doctor makes, run through
// pkexec (org.zirah.doctor.policy: an administrator's password, kept a few
// minutes). Only one so far: a start that waits for a network drive that's
// gone (Start-up › "Don't wait for it", and Undo in the Doctor's log).
//
//   zirah-doctor-helper wait-less MOUNTPOINT    nofail (and x-systemd.device-timeout=10s) on that drive's line
//   zirah-doctor-helper wait-again MOUNTPOINT   both taken off again
//
// On the install stick only (/run/zirah/install-stick; the stick's polkit rule lets Try
// Zirah's guest run these without a password, src/admin/50-zirah-install-stick.rules),
// for "Will Zirah work on this computer?" (board PcCheck). The stick's own space is
// root's, so its guest keeps the check there through these:
//   zirah-doctor-helper check-id             this computer's id (common/checkid.h), on standard output
//   zirah-doctor-helper check-keep           the report (JSON, on standard input, 128 KB at most) kept as
//                                            /var/lib/zirah/checks/<id>.json, for the stick's next start
//                                            and for Install Zirah to take along
//   zirah-doctor-helper check-forget         this computer's report off the stick (and its add-on note)
//   zirah-doctor-helper check-restart ADDON  the next start's guest opens the check where it was
//                                            (/var/lib/zirah/checks/resume), and Install Zirah takes ADDON
//                                            along (<id>.addons) when it loaded; "-" for none
//
// Only /etc/fstab, only the one line whose mount point is MOUNTPOINT exactly,
// and only a network drive (nfs, cifs, smb3, sshfs, or _netdev): anything else
// is refused. Nothing else on the line changes, nor any other line. The file
// is written whole or not at all, with a copy of how it was in
// /etc/fstab.zirah-doctor, and systemd reads it again.
//
// Exit: 0 done (or nothing to do), 2 bad arguments, 3 no such network drive,
// 4 the file couldn't be read or written.
#include "helperutil.h"
#include "../../common/checkid.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace helper;

namespace {

const char *kFstab = "/etc/fstab";
const char *kBackup = "/etc/fstab.zirah-doctor";
const char *kTimeout = "x-systemd.device-timeout=10s";   // only ours is taken off again
constexpr size_t kMost = 1 << 20;
// TESTS ONLY (pkexec drops it, and root never reads it): a folder holding a made-up /etc; nothing is run then
std::string g_root;

// A mount point as Doctor sends it: absolute, printable, no "..", not too long
bool mountOk(const std::string &m)
{
    if (m.empty() || m.size() > 4096 || m[0] != '/') return false;
    for (const unsigned char c : m)
        if (c < 0x20 || c == 0x7f) return false;
    if (m.find("/../") != std::string::npos || (m.size() >= 3 && m.compare(m.size() - 3, 3, "/..") == 0)) return false;
    return true;
}

// The path without a slash at its end (but "/" stays)
std::string clean(std::string p)
{
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

// fstab writes a space as \040, a tab as \011 and so on
std::string unoctal(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            const std::string o = s.substr(i + 1, 3);
            if (o[0] >= '0' && o[0] <= '3' && o[1] >= '0' && o[1] <= '7' && o[2] >= '0' && o[2] <= '7') {
                out.push_back(char((o[0] - '0') * 64 + (o[1] - '0') * 8 + (o[2] - '0')));
                i += 3;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

// A line cut into its fields, with where each starts and ends, so only one can be put back changed
struct Field { size_t at, len; };
std::vector<Field> fields(const std::string &line)
{
    std::vector<Field> f;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size()) break;
        const size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
        f.push_back({start, i - start});
    }
    return f;
}

std::vector<std::string> split(const std::string &s, char by)
{
    std::vector<std::string> out;
    size_t from = 0;
    while (from <= s.size()) {
        const size_t at = s.find(by, from);
        const std::string part = s.substr(from, at == std::string::npos ? std::string::npos : at - from);
        if (!part.empty()) out.push_back(part);
        if (at == std::string::npos) break;
        from = at + 1;
    }
    return out;
}

bool has(const std::vector<std::string> &opts, const std::string &o)
{
    for (const std::string &x : opts)
        if (x == o) return true;
    return false;
}

bool network(const std::string &source, const std::string &type, const std::vector<std::string> &opts)
{
    static const char *types[] = {"nfs", "nfs4", "cifs", "smb3", "smbfs", "sshfs", "fuse.sshfs", "davfs"};
    for (const char *t : types)
        if (type == t) return true;
    return has(opts, "_netdev") || source.rfind("sshfs#", 0) == 0;
}

int change(const std::string &verb, const std::string &mount)
{
    const std::string path = g_root + kFstab;
    struct stat st;
    if (lstat(path.c_str(), &st) != 0) return refuse("There is no list of drives (/etc/fstab).", 3);
    if (!S_ISREG(st.st_mode)) return refuse("/etc/fstab isn’t a plain file; it’s left as it is.", 4);
    const std::string text = readFile(path, kMost + 1);
    if (text.size() > kMost) return refuse("/etc/fstab is too big to change safely.", 4);

    // Every line as it is, empty ones too, so the file is put back the same but for one line
    std::vector<std::string> lines;
    for (size_t from = 0;;) {
        const size_t at = text.find('\n', from);
        if (at == std::string::npos) { lines.push_back(text.substr(from)); break; }
        lines.push_back(text.substr(from, at - from));
        from = at + 1;
    }
    const std::string want = clean(mount);
    int found = -1, count = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string &l = lines[i];
        const std::vector<Field> f = fields(l);
        if (f.size() < 3 || l[f[0].at] == '#') continue;
        if (clean(unoctal(l.substr(f[1].at, f[1].len))) != want) continue;
        found = int(i);
        ++count;
    }
    if (count == 0) return refuse("No drive in /etc/fstab has that mount point.", 3);
    if (count > 1) return refuse("More than one line in /etc/fstab has that mount point; none is changed.", 3);

    std::string &l = lines[size_t(found)];
    const std::vector<Field> f = fields(l);
    const std::string source = unoctal(l.substr(f[0].at, f[0].len)), type = l.substr(f[2].at, f[2].len);
    const bool hasOptions = f.size() >= 4;
    std::vector<std::string> opts = hasOptions ? split(l.substr(f[3].at, f[3].len), ',') : std::vector<std::string>{"defaults"};
    if (!network(source, type, opts)) return refuse("That isn’t a network drive; it’s left as it is.", 3);

    std::vector<std::string> next;
    if (verb == "wait-less") {
        next = opts;
        bool timeout = false;
        for (const std::string &o : opts) timeout = timeout || o.rfind("x-systemd.device-timeout=", 0) == 0;
        if (!has(next, "nofail")) next.push_back("nofail");
        if (!timeout) next.push_back(kTimeout);
    } else {
        for (const std::string &o : opts)
            if (o != "nofail" && o != kTimeout) next.push_back(o);
        if (next.empty()) next.push_back("defaults");
    }
    if (next == opts) return 0;   // as asked already
    std::string joined;
    for (const std::string &o : next) joined += (joined.empty() ? "" : ",") + o;
    if (hasOptions) l.replace(f[3].at, f[3].len, joined);
    else l += "\t" + joined + "\t0\t0";

    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) out += lines[i] + (i + 1 < lines.size() ? "\n" : "");
    const mode_t mode = st.st_mode & 07777;
    if (!writeFile(g_root + kBackup, text, mode)) return refuse("The copy of /etc/fstab couldn’t be written; nothing is changed.", 4);
    if (!writeFile(path, out, mode)) return refuse("/etc/fstab couldn’t be written; it is as it was.", 4);
    // systemd makes its mount units from the file: it reads it again now
    if (g_root.empty()) run({"/usr/bin/systemctl", "daemon-reload"});
    return 0;
}

// ---- "Will Zirah work on this computer?", on the install stick ----

const char *kChecks = "/var/lib/zirah/checks";

std::string checksDir() { return g_root + kChecks; }

bool onStick()
{
    return access((g_root + "/run/zirah/install-stick").c_str(), F_OK) == 0;
}

bool makeChecksDir()
{
    std::string path;
    for (const std::string &part : {std::string("/var/lib/zirah"), std::string(kChecks)}) {
        path = g_root + part;
        if (mkdir(path.c_str(), 0755) != 0 && errno != EEXIST) return false;
    }
    struct stat st{};
    return lstat(checksDir().c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid();
}

int check(const std::string &what, const std::string &arg)
{
    if (!onStick()) return refuse("Only on the install stick: an installed Zirah keeps the check in your own folder.", 3);
    const std::string id = zirah::checkid::thisComputer(g_root);
    if (what == "check-id") { std::printf("%s\n", id.c_str()); return 0; }
    if (!makeChecksDir()) return refuse("The stick’s folder for checks couldn’t be made.", 4);
    const std::string file = checksDir() + "/" + id + ".json", addons = checksDir() + "/" + id + ".addons";
    if (what == "check-keep") {
        std::string in;
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, stdin)) > 0 && in.size() <= zirah::checkid::kReportMost) in.append(buf, n);
        if (!zirah::checkid::reportOk(in, id)) return refuse("That isn’t a check report of this computer.", 2);
        if (!writeFile(file, in, 0644)) return refuse("The report couldn’t be kept on the stick.", 4);
        sync();
        return 0;
    }
    if (what == "check-forget") {
        unlink(file.c_str());
        unlink(addons.c_str());
        sync();
        return 0;
    }
    if (what == "check-restart") {
        // An add-on's name as zirah-updated knows it, or "-"
        if (arg != "-" && !zirah::checkid::addonName(arg)) return refuse("That isn’t an add-on.", 2);
        if (arg != "-" && !writeFile(addons, arg + "\n", 0644)) return refuse("The stick couldn’t note the add-on.", 4);
        if (!writeFile(checksDir() + "/resume", "id=" + id + "\n", 0644)) return refuse("The stick couldn’t note where the check was.", 4);
        sync();
        return 0;
    }
    return 2;
}

}   // namespace

int main(int argc, char **argv)
{
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (!std::getenv("PKEXEC_UID") && geteuid() != 0)
        if (const char *root = std::getenv("ZIRAH_DOCTOR_TEST_ROOT")) g_root = root;
    if (g_root.empty() && geteuid() != 0) return refuse("Only an administrator can change the list of drives.", 4);
    if ((a.size() == 1 && (a[0] == "check-id" || a[0] == "check-keep" || a[0] == "check-forget"))
        || (a.size() == 2 && a[0] == "check-restart"))
        return check(a[0], a.size() == 2 ? a[1] : std::string());
    if (a.size() == 2 && (a[0] == "wait-less" || a[0] == "wait-again")) {
        if (!mountOk(a[1])) return refuse("That isn’t a mount point.", 2);
        return change(a[0], a[1]);
    }
    std::fprintf(stderr, "usage: zirah-doctor-helper wait-less|wait-again MOUNTPOINT | check-id | check-keep | check-forget | check-restart ADDON|-\n");
    return 2;
}
