// zirah-parts-helper: the hands of Disks (src/diskusage, once Disk Usage).
// Root, through pkexec only (polkit actions org.zirah.disks.*): looking
// needs no password, every change asks for an administrator's. C++ without
// Qt, like the other helpers. Its JSON reader, its program runner and its
// look at Windows are Install Zirah's (install-helper.cpp), kept in step by
// hand. Everything it prints is JSON, one object per line, on standard output.
//
//   look
//       {"disks":[…],"rootEncrypted":bool} — every disk: its partitions as
//       the partition table has them (start, size, type, names, file system,
//       how full, where open), what each one is to Zirah ("role": esp, msr,
//       winre, zirah-boot, zirah (a system copy: slot "a" or "b", its
//       version, running or not), files (the data partition), place (one Disks
//       made), windows, bitlocker, ntfs, swap, data, other) and whether Disks
//       may change it ("locked"); the empty space between them ("gaps"), the
//       disk's spare partition table left in the middle by a copy onto a
//       bigger disk ("misplaced"), Windows' state (shut down fully,
//       BitLocker, how small it can be made), whether it holds Zirah
//       Backup's copies.
//   shrink-windows DISK PART BYTES
//       Windows' partition made BYTES big: ntfsresize --check, a dry run,
//       ntfsresize (it moves the files near its end inside the partition),
//       then the partition itself, from the same start; checked again.
//   make-place DISK START BYTES zirah|shared NAME
//       A new "place for files" in empty space: a partition, then either
//       LUKS2 with a random key kept on the (encrypted) data partition and
//       ext4 (zirah: it opens with Your files at start-up, zirah-places)
//       or exFAT (shared: Windows and Macs read it too). Opened at once at
//       /media/USER/NAME, so Files shows it.
//   set-up DISK zirah|shared NAME [BYTES NAME2]
//       An empty disk inside the computer: a new partition table and one
//       place, or two (the first BYTES big).
//   erase DISK zirah|shared NAME
//       A disk inside the computer erased (its parts closed first, its
//       places forgotten) and set up as one place. Never the disk Zirah
//       runs from, nor a drive you plugged in (Disks erases those through
//       udisks2, as Files formats them).
//   grow-files
//       Your files (the data partition) grows into the empty space right
//       after it, while Zirah runs: the spare partition table goes to the
//       disk's end, then the partition, its encryption (with the management
//       key) and its file system (ext4 with resize2fs; btrfs and XFS, which
//       Install Zirah's "Choose my own" can make, with zirah-growfs), in
//       that order. Zirah's start-up would grow it too (systemd-repart),
//       unless Install Zirah gave it a size of its own; this does it now.
//   restart-to-stick DISK
//       The next start (only the next) goes to the Zirah USB stick DISK:
//       an entry in the firmware's start list and BootNext. Repair there
//       makes Your files smaller (install-helper shrink-files).
//   swap-start | swap-on | swap-stop
//       At start-up and shutdown (zirah-swap.service; polkit has no action
//       for them): Zirah's own swap part (see "Swap" below) encrypted with a
//       new random key and made swap (swap-start), then turned on below zram
//       (swap-on, zirah-swap-on.service, outside zirah-swap's wall); or
//       off and closed.
//   lend-space-make [FILE BYTES] | lend-space-open [FILE] | lend-space-close | lend-space-wipe [FILE]
//       Root only (zirah-lendd, src/lend; never through pkexec): the space of
//       someone this computer is lent to. Without FILE, Zirah's swap part:
//       swap turned off (what's in it back into memory), the lent mark
//       written (swap-start then leaves the part alone, even after a power
//       cut), LUKS2 with the key on standard input (64 bytes) and ext4,
//       open as /dev/mapper/zirah-lend. With FILE (a kept desktop: a sparse
//       file under /var/lib/zirah/lend/kept/), the same in that file.
//       -open opens it again (after a restart), -close closes it, -wipe
//       destroys its header and key slots (nothing can be read back), and
//       for the swap part makes it swap again (the mark gone, swap-start);
//       a FILE is removed.
//   swap-size BYTES
//       Zirah's own swap part made BYTES big (its end stays, its start moves:
//       into empty space before it, or giving room to Your files, which can
//       then Grow), or removed (0). Turned off first, then on again.
//   open-places
//       At start-up (zirah-places.service; polkit has no action for it), and
//       by Welcome once it has made the first account: every place opened
//       and mounted for its owner. First the places Install Zirah's "Choose
//       my own" made (the install mark's place= lines, which the initrd
//       copied to /run/zirah-start/installed), once there's an account to
//       own them: shared ones (exFAT already) written down, Zirah-only ones
//       (a blank partition) encrypted and formatted; only partitions on the
//       disk Zirah runs from, only once (installer-places-taken).
//
// Changes print {"stage":"…","pct":N,"message":"…"} lines as they go, then
// {"ok":true,…} or {"error":"…"}. Tools it needs and can't find are named.
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/swap.h>
#include <sys/vfs.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace
{
using u64 = std::uint64_t;
constexpr u64 MiB = 1024ull * 1024;
constexpr u64 GiB = 1024ull * MiB;
// Windows keeps this much free space beyond what it uses, at the least (as the installer)
constexpr u64 kWindowsBreathe = 10 * GiB;
// A GPT's spare table at the disk's end: 128 entries of 128 bytes, and its header (one sector)
constexpr u64 kGptEntries = 16384;
// Empty space smaller than this isn't shown (what alignment leaves between parts)
constexpr u64 kSmallestGap = 16 * MiB;

// GPT partition types (the Discoverable Partitions Specification, Microsoft's)
constexpr const char *kEsp = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b";
constexpr const char *kXbootldr = "bc13c2ff-59e6-4262-a352-b275fd6f7172";
constexpr const char *kMsData = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7";
constexpr const char *kMsr = "e3c9e316-0b5c-4db8-817d-f92df00215ae";
constexpr const char *kWinRe = "de94bba4-06d1-4d40-a16a-bfd50179d6ac";
constexpr const char *kLinux = "0fc63daf-8483-4772-8e79-3d69d8477de4";
constexpr const char *kSwap = "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f";
// Zirah's own, for either kind of computer: /usr, its verity and signature, and root (the data partition)
const std::set<std::string> kUsrTypes{"b0e01050-ee5f-4390-949a-9101b17104e9", "8484680c-9521-48c6-9c11-b0720656f69e"};
const std::set<std::string> kUsrExtraTypes{"6e11a4e7-fbca-4ded-b9e9-e1a512bb664e", "77ff5f63-e7b6-4633-acf4-1565b864c0e6",
                                           "c23ce4ff-44bd-4b00-b2d4-b41b3419e02a", "e7bb33fb-06cf-4e81-8273-e543b413e2e2"};
const std::set<std::string> kRootTypes{"b921b045-1df0-41c3-af44-4c6f280d3fae", "4f68bce3-e8cd-4db1-96e7-fbcaf984b709"};

// Disks' places and their keys, on the data partition (encrypted on a computer Install Zirah set up)
constexpr const char *kDiskDir = "/var/lib/zirah/disk";
constexpr const char *kPlacesFile = "/var/lib/zirah/disk/places.json";
constexpr const char *kKeysDir = "/var/lib/zirah/disk/places";
// Places Repair left to make (install-helper shrink-files, from the stick)
constexpr const char *kPendingFile = "/var/lib/zirah/disk/pending.json";
// The disk key's management slot (zirah-disk-helper): how the running system gets into LUKS
constexpr const char *kManagementKey = "/var/lib/zirah/disk/management.key";
constexpr const char *kStickEntry = "Zirah USB stick (Repair)";
// Install Zirah's mark as the initrd copied it, and the note that its places were taken
constexpr const char *kInstallMark = "/run/zirah-start/installed";
constexpr const char *kInstallerPlacesTaken = "/var/lib/zirah/disk/installer-places-taken";

struct Failure { std::string why; };
[[noreturn]] void fail(const std::string &why) { throw Failure{why}; }

// ---- JSON: a small reader (lsblk, sfdisk, places.json) and writing ----

struct J
{
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<J> a;
    std::vector<std::pair<std::string, J>> o;
    const J &operator[](const std::string &key) const
    {
        static const J none;
        for (const auto &p : o)
            if (p.first == key) return p.second;
        return none;
    }
    std::string str() const
    {
        if (kind == Str) return s;
        if (kind == Num) return std::to_string((long long)n);
        if (kind == Bool) return b ? "1" : "0";
        return {};
    }
    u64 num() const
    {
        if (kind == Num) return n < 0 ? 0 : u64(n);
        if (kind == Str) return std::strtoull(s.c_str(), nullptr, 10);
        return 0;
    }
    bool yes() const { return kind == Bool ? b : kind == Num ? n != 0 : (s == "1" || s == "true"); }
};

struct JsonReader
{
    const std::string &t;
    size_t i = 0;
    void ws() { while (i < t.size() && std::isspace((unsigned char)t[i])) ++i; }
    bool eat(char c) { ws(); if (i < t.size() && t[i] == c) { ++i; return true; } return false; }
    std::string string()
    {
        std::string out;
        if (!eat('"')) return out;
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c != '\\' || i >= t.size()) { out += c; continue; }
            c = t[i++];
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                unsigned v = std::strtoul(t.substr(i, 4).c_str(), nullptr, 16);
                i += 4;
                if (v < 0x80) out += char(v);
                else if (v < 0x800) { out += char(0xC0 | (v >> 6)); out += char(0x80 | (v & 0x3F)); }
                else { out += char(0xE0 | (v >> 12)); out += char(0x80 | ((v >> 6) & 0x3F)); out += char(0x80 | (v & 0x3F)); }
                break;
            }
            default: out += c;
            }
        }
        ++i;
        return out;
    }
    J value(int depth = 0)
    {
        J v;
        ws();
        if (i >= t.size() || depth > 64) return v;
        const char c = t[i];
        if (c == '{') {
            ++i;
            v.kind = J::Obj;
            if (eat('}')) return v;
            do {
                ws();
                std::string k = string();
                if (!eat(':')) break;
                v.o.emplace_back(k, value(depth + 1));
            } while (eat(','));
            eat('}');
        } else if (c == '[') {
            ++i;
            v.kind = J::Arr;
            if (eat(']')) return v;
            do v.a.push_back(value(depth + 1));
            while (eat(','));
            eat(']');
        } else if (c == '"') {
            v.kind = J::Str;
            v.s = string();
        } else if (t.compare(i, 4, "true") == 0) { v.kind = J::Bool; v.b = true; i += 4; }
        else if (t.compare(i, 5, "false") == 0) { v.kind = J::Bool; i += 5; }
        else if (t.compare(i, 4, "null") == 0) { i += 4; }
        else {
            char *end = nullptr;
            v.n = std::strtod(t.c_str() + i, &end);
            v.kind = J::Num;
            i = size_t(end - t.c_str());
            if (end == t.c_str()) ++i;
        }
        return v;
    }
};
J parseJson(const std::string &text) { JsonReader r{text}; return r.value(); }

std::string q(const std::string &s)
{
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += char(c);
    }
    return out + "\"";
}
std::string num(u64 v) { return std::to_string(v); }
std::string snum(long long v) { return std::to_string(v); }
std::string flag(bool v) { return v ? "true" : "false"; }

void emit(const std::string &line)
{
    // The window may have been closed: the change goes on (SIGPIPE is ignored)
    std::string l = line + "\n";
    ssize_t w = write(STDOUT_FILENO, l.data(), l.size());
    (void)w;
}
void progress(const char *stage, int pct, const std::string &message)
{
    emit(std::string("{\"stage\":") + q(stage) + ",\"pct\":" + std::to_string(std::clamp(pct, 0, 100)) + ",\"message\":" + q(message) + "}");
}

// ---- small things ----

std::string lower(std::string s)
{
    for (char &c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string trim(std::string s)
{
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
    return s.substr(i);
}
std::string readFile(const std::string &path, size_t limit = 1 << 20)
{
    std::string s;
    FILE *f = std::fopen(path.c_str(), "re");
    if (!f) return s;
    char buf[65536];
    size_t n;
    while (s.size() < limit && (n = std::fread(buf, 1, std::min(sizeof buf, limit - s.size()), f)) > 0) s.append(buf, n);
    std::fclose(f);
    return s;
}
// A file written whole or not at all (a temporary one beside it, then renamed)
bool writeFile(const std::string &path, const std::string &data, mode_t mode)
{
    const std::string tmp = path + ".new";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, mode);
    if (fd < 0) return false;
    bool ok = fchmod(fd, mode) == 0;
    size_t done = 0;
    while (ok && done < data.size()) {
        const ssize_t w = write(fd, data.data() + done, data.size() - done);
        if (w <= 0) ok = false;
        else done += size_t(w);
    }
    ok = ok && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}
bool exists(const std::string &p) { struct stat st{}; return lstat(p.c_str(), &st) == 0; }
bool isDir(const std::string &p) { struct stat st{}; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
std::string baseName(const std::string &p) { const size_t s = p.rfind('/'); return s == std::string::npos ? p : p.substr(s + 1); }
std::string dirName(const std::string &p) { const size_t s = p.rfind('/'); return s == std::string::npos ? "." : p.substr(0, s); }
u64 roundUp(u64 v, u64 to) { return (v + to - 1) / to * to; }
u64 roundDown(u64 v, u64 to) { return v / to * to; }
std::string gb(u64 bytes)
{
    char b[32];
    const double g = double(bytes) / 1e9;
    if (g < 1) std::snprintf(b, sizeof b, "%.0f MB", double(bytes) / 1e6);
    else std::snprintf(b, sizeof b, g >= 100 ? "%.0f GB" : "%.1f GB", g);
    return b;
}
// The first `n` characters of UTF-8 text (labels have limits in characters)
std::string firstChars(const std::string &s, size_t n)
{
    size_t i = 0, count = 0;
    while (i < s.size() && count < n) {
        const unsigned char c = (unsigned char)s[i];
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        ++count;
    }
    return s.substr(0, std::min(i, s.size()));
}
// ...and at most `n` bytes, cut where a character ends (ext4's label: 16 bytes)
std::string firstBytes(const std::string &s, size_t n)
{
    if (s.size() <= n) return s;
    size_t i = n;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) --i;
    return s.substr(0, i);
}

// ---- running programs ----

std::string tool(const std::string &name)
{
    for (const char *dir : {"/usr/sbin/", "/usr/bin/", "/sbin/", "/bin/"})
        if (access((std::string(dir) + name).c_str(), X_OK) == 0) return dir + name;
    return {};
}
std::string need(const std::string &name, const std::string &package)
{
    const std::string p = tool(name);
    if (p.empty()) fail(name + " isn’t on this system. Disks needs it for this (Debian package " + package + ").");
    return p;
}

struct Result
{
    int status = -1;
    std::string out, err;
};

// A program, without a shell, with a small fixed environment; `input` goes to
// its standard input; `seen` gets everything it has printed so far, whenever
// more comes (progress)
Result run(const std::vector<std::string> &argv, const std::string &input = {},
           const std::function<void(const std::string &)> &seen = {})
{
    Result r;
    int out[2], err[2], in[2];
    if (pipe2(out, O_CLOEXEC) != 0 || pipe2(err, O_CLOEXEC) != 0 || pipe2(in, O_CLOEXEC) != 0) return r;
    const pid_t pid = fork();
    if (pid < 0) return r;
    if (pid == 0) {
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(err[1], STDERR_FILENO);
        std::vector<char *> args;
        for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        char *env[] = {const_cast<char *>("PATH=/usr/sbin:/usr/bin:/sbin:/bin"), const_cast<char *>("LC_ALL=C.UTF-8"),
                       const_cast<char *>("SYSTEMD_PAGER="), const_cast<char *>("SYSTEMD_COLORS=0"), nullptr};
        signal(SIGPIPE, SIG_DFL);
        execve(args[0], args.data(), env);
        _exit(127);
    }
    close(in[0]); close(out[1]); close(err[1]);
    if (!input.empty()) { ssize_t w = write(in[1], input.data(), input.size()); (void)w; }
    close(in[1]);
    pollfd fds[2] = {{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
    int open = 2;
    char buf[8192];
    auto last = std::chrono::steady_clock::now();
    while (open > 0) {
        const int n = poll(fds, 2, 500);
        if (n < 0) { if (errno == EINTR) continue; break; }
        bool more = false;
        for (int k = 0; k < 2; ++k) {
            if (fds[k].fd < 0 || !(fds[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const ssize_t got = read(fds[k].fd, buf, sizeof buf);
            if (got > 0) { (k == 0 ? r.out : r.err).append(buf, size_t(got)); more = true; }
            else { close(fds[k].fd); fds[k].fd = -1; --open; }
        }
        if (more && seen && std::chrono::steady_clock::now() - last >= std::chrono::milliseconds(400)) {
            last = std::chrono::steady_clock::now();
            seen(r.out + r.err);
        }
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    r.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}
// The last line a program printed, for messages
std::string lastWords(const Result &r)
{
    std::string s = trim(r.err.empty() ? r.out : r.err);
    const size_t nl = s.rfind('\n');
    s = nl == std::string::npos ? s : s.substr(nl + 1);
    const size_t cr = s.rfind('\r');
    return trim(cr == std::string::npos ? s : s.substr(cr + 1));
}
void settle()
{
    if (const std::string u = tool("udevadm"); !u.empty()) run({u, "settle", "--timeout=20"});
}

// ---- mounts for looking: all in a private namespace ----

std::string g_work;   // /run/zirah-parts.XXXXXX
std::vector<std::string> g_mounts;
void privateMounts()
{
    if (unshare(CLONE_NEWNS) != 0 || mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0)
        fail("The helper couldn’t keep its work to itself (a private mount namespace).");
    char tmpl[] = "/run/zirah-parts.XXXXXX";
    if (!mkdtemp(tmpl)) fail("The helper couldn’t make its working folder in /run.");
    g_work = tmpl;
}
std::string newDir(const std::string &name)
{
    const std::string d = g_work + "/" + name;
    mkdir(d.c_str(), 0700);
    return d;
}
bool mountFs(const std::string &dev, const std::string &dir, const std::string &type, bool readOnly, const std::string &options = {})
{
    unsigned long flags = MS_NOSUID | MS_NODEV | MS_NOEXEC | MS_NOATIME;
    if (readOnly) flags |= MS_RDONLY;
    if (mount(dev.c_str(), dir.c_str(), type.c_str(), flags, options.empty() ? nullptr : options.c_str()) == 0) {
        g_mounts.push_back(dir);
        return true;
    }
    return false;
}
// NTFS read-only: the kernel's ntfs3, or ntfs-3g
bool mountNtfs(const std::string &dev, const std::string &dir)
{
    if (mountFs(dev, dir, "ntfs3", true)) return true;
    if (const std::string n3g = tool("ntfs-3g"); !n3g.empty()) {
        const Result r = run({n3g, "-o", "ro,noexec,nosuid,nodev", dev, dir});
        if (r.status == 0) { g_mounts.push_back(dir); return true; }
    }
    return false;
}
void unmount(const std::string &dir)
{
    if (umount2(dir.c_str(), 0) != 0) umount2(dir.c_str(), MNT_DETACH);
    g_mounts.erase(std::remove(g_mounts.begin(), g_mounts.end(), dir), g_mounts.end());
}
void cleanUp()
{
    for (auto it = g_mounts.rbegin(); it != g_mounts.rend(); ++it) umount2(it->c_str(), MNT_DETACH);
    g_mounts.clear();
    if (!g_work.empty()) { rmdir(g_work.c_str()); run({"/bin/rm", "-rf", "--one-file-system", g_work}); }
}
// A name in a folder, ignoring case (NTFS and FAT names as Windows writes them)
std::string findCi(const std::string &dir, const std::string &name)
{
    DIR *d = opendir(dir.c_str());
    if (!d) return {};
    std::string found;
    while (dirent *e = readdir(d))
        if (lower(e->d_name) == lower(name)) { found = dir + "/" + e->d_name; break; }
    closedir(d);
    return found;
}
std::string findPathCi(const std::string &root, const std::vector<std::string> &parts)
{
    std::string at = root;
    for (const std::string &p : parts) {
        at = findCi(at, p);
        if (at.empty()) return {};
    }
    return at;
}

// ---- where things are mounted, and what holds a partition ----

// "major:minor" → where it's mounted (as the kernel says now)
std::map<std::string, std::vector<std::string>> mountTable()
{
    std::map<std::string, std::vector<std::string>> out;
    const std::string text = readFile("/proc/self/mountinfo", 4 << 20);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        std::vector<std::string> f;
        size_t a = 0;
        while (a < line.size()) {
            size_t b = line.find(' ', a);
            if (b == std::string::npos) b = line.size();
            f.push_back(line.substr(a, b - a));
            a = b + 1;
        }
        if (f.size() < 5) continue;
        std::string at;
        for (size_t i = 0; i < f[4].size(); ++i) {   // octal escapes: \040 is a space
            if (f[4][i] == '\\' && i + 3 < f[4].size()) {
                at += char(std::strtol(f[4].substr(i + 1, 3).c_str(), nullptr, 8));
                i += 3;
            } else {
                at += f[4][i];
            }
        }
        if (at.rfind("/run/zirah-parts.", 0) == 0) continue;   // this helper's own looks
        out[f[2]].push_back(at);
    }
    return out;
}
std::string devNumber(const std::string &name) { return trim(readFile("/sys/class/block/" + name + "/dev", 64)); }
// The device-mapper devices built on a partition (its LUKS, for example), and theirs
void holders(const std::string &name, std::vector<std::string> &out, int depth = 0)
{
    if (depth > 6) return;
    DIR *d = opendir(("/sys/class/block/" + name + "/holders").c_str());
    if (!d) return;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        out.push_back(e->d_name);
        holders(e->d_name, out, depth + 1);
    }
    closedir(d);
}
std::string dmName(const std::string &name) { return trim(readFile("/sys/class/block/" + name + "/dm/name", 256)); }
// Where a partition is open: mounted itself, or through what's built on it
std::vector<std::string> mountsOf(const std::string &name, const std::map<std::string, std::vector<std::string>> &table)
{
    std::vector<std::string> out;
    std::vector<std::string> names{name};
    holders(name, names);
    for (const std::string &n : names) {
        const auto it = table.find(devNumber(n));
        if (it != table.end()) out.insert(out.end(), it->second.begin(), it->second.end());
    }
    return out;
}

// The partitions (or whole disks) under a block device, through device-mapper
void leaves(const std::string &sysPath, std::set<std::string> &parts, std::set<std::string> &disks, int depth = 0)
{
    if (depth > 8) return;
    char real[PATH_MAX];
    if (!realpath(sysPath.c_str(), real)) return;
    const std::string p = real;
    bool any = false;
    if (DIR *d = opendir((p + "/slaves").c_str())) {
        while (dirent *e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            any = true;
            leaves("/sys/class/block/" + std::string(e->d_name), parts, disks, depth + 1);
        }
        closedir(d);
    }
    if (any) return;
    if (exists(p + "/partition")) {
        parts.insert("/dev/" + baseName(p));
        disks.insert("/dev/" + baseName(dirName(p)));
    } else {
        disks.insert("/dev/" + baseName(p));
    }
}
// What's under a mount point: its partitions and disks
void under(const char *mountPoint, std::set<std::string> &parts, std::set<std::string> &disks)
{
    struct stat st{};
    if (stat(mountPoint, &st) != 0 || major(st.st_dev) == 0) return;
    leaves("/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev)), parts, disks);
}
// The device mounted at a mount point (/: /dev/mapper/root, or the partition)
std::string sourceOf(const char *mountPoint)
{
    struct stat st{};
    if (stat(mountPoint, &st) != 0 || major(st.st_dev) == 0) return {};
    char real[PATH_MAX];
    const std::string sys = "/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev));
    if (!realpath(sys.c_str(), real)) return {};
    const std::string name = baseName(real);
    const std::string dm = dmName(name);
    return dm.empty() ? "/dev/" + name : "/dev/mapper/" + dm;
}
// The disks Zirah runs from: under /, /usr, the start-up partitions and swap
std::set<std::string> bootDisks(std::set<std::string> *bootParts = nullptr)
{
    std::set<std::string> parts, disks;
    for (const char *mp : {"/", "/usr", "/boot", "/efi", "/var", "/home", "/run/initramfs/live"}) under(mp, parts, disks);
    const std::string swaps = readFile("/proc/swaps", 1 << 16);
    size_t pos = swaps.find('\n');
    while (pos != std::string::npos && pos + 1 < swaps.size()) {
        const size_t nl = swaps.find('\n', pos + 1);
        const std::string line = swaps.substr(pos + 1, nl == std::string::npos ? std::string::npos : nl - pos - 1);
        pos = nl;
        const std::string dev = line.substr(0, line.find_first_of(" \t"));
        struct stat st{};
        if (dev.rfind("/dev/", 0) == 0 && stat(dev.c_str(), &st) == 0 && S_ISBLK(st.st_mode))
            leaves("/sys/dev/block/" + std::to_string(major(st.st_rdev)) + ":" + std::to_string(minor(st.st_rdev)), parts, disks);
    }
    if (bootParts) *bootParts = parts;
    return disks;
}

// ---- disks ----

struct Part
{
    std::string path, name;
    int number = 0;
    u64 start = 0, size = 0;                 // bytes
    std::string type, label, uuid, attrs;     // GPT: type GUID, name, PARTUUID (lower case)
    std::string fs, fsLabel;
    long long used = -1;                      // bytes (-1: not known)
    std::vector<std::string> mounts;
    std::string role, slot, version;
    bool running = false, locked = false;
    std::string placeName, placeKind;
};
struct Disk
{
    std::string path, name, model, vendor, serial, tran, pttype;
    u64 size = 0, sector = 512, firstUsable = 0, lastUsable = 0;   // bytes (lastUsable: the end, exclusive)
    bool removable = false, readOnly = false, rotational = false;
    std::vector<Part> parts;
};

// Where usable space really ends: before the spare table at the disk's end
u64 realEnd(const Disk &d) { return d.size > kGptEntries + 2 * d.sector ? d.size - kGptEntries - d.sector : d.size; }

std::string sysName(const std::string &devPath) { return baseName(devPath); }

// The partition table as sfdisk reads it: start, size, type, UUID and name per partition
void readTable(Disk &d)
{
    d.parts.clear();
    d.pttype.clear();
    const Result r = run({need("sfdisk", "fdisk"), "--json", d.path});
    if (r.status != 0) return;
    const J t = parseJson(r.out)["partitiontable"];
    d.pttype = t["label"].str();
    d.sector = t["sectorsize"].num() ? t["sectorsize"].num() : 512;
    d.firstUsable = t["firstlba"].num() * d.sector;
    d.lastUsable = t["lastlba"].num() ? (t["lastlba"].num() + 1) * d.sector : d.size;
    if (d.pttype == "dos") { d.firstUsable = std::max<u64>(d.firstUsable, MiB); d.lastUsable = d.size; }
    for (const J &p : t["partitions"].a) {
        Part part;
        part.path = p["node"].str();
        part.name = sysName(part.path);
        part.start = p["start"].num() * d.sector;
        part.size = p["size"].num() * d.sector;
        part.type = lower(p["type"].str());
        part.uuid = lower(p["uuid"].str());
        part.label = p["name"].str();
        part.attrs = p["attrs"].str();
        size_t k = part.name.size();
        while (k > 0 && std::isdigit((unsigned char)part.name[k - 1])) --k;
        part.number = std::atoi(part.name.c_str() + k);
        // MBR: extended partitions are containers, not places
        if (d.pttype == "dos" && (part.type == "5" || part.type == "f" || part.type == "85")) continue;
        d.parts.push_back(part);
    }
    std::sort(d.parts.begin(), d.parts.end(), [](const Part &a, const Part &b) { return a.start < b.start; });
}

// What's in a partition, probed from the device itself (not a cache)
// blkid -o export writes values as the shell would read them: "Sam\ Photos"
std::string unshell(const std::string &v)
{
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '\\' && i + 1 < v.size()) ++i;
        out += v[i];
    }
    return out;
}
void probe(Part &p)
{
    const std::string bl = tool("blkid");
    if (bl.empty()) return;
    const Result r = run({bl, "-p", "-o", "export", p.path});
    size_t pos = 0;
    while (pos < r.out.size()) {
        size_t nl = r.out.find('\n', pos);
        if (nl == std::string::npos) nl = r.out.size();
        const std::string line = r.out.substr(pos, nl - pos);
        pos = nl + 1;
        if (line.rfind("TYPE=", 0) == 0) p.fs = line.substr(5);
        else if (line.rfind("LABEL=", 0) == 0) p.fsLabel = unshell(line.substr(6));
    }
}

bool g_test = false;   // ZIRAH_PARTS_TEST=1, as root without pkexec: see listDisks

std::vector<Disk> listDisks()
{
    const Result r = run({need("lsblk", "util-linux"), "--json", "-b", "-d", "-o", "NAME,PATH,SIZE,TYPE,MODEL,VENDOR,SERIAL,TRAN,RM,HOTPLUG,RO,ROTA"});
    if (r.status != 0) fail("lsblk couldn’t list the disks: " + lastWords(r));
    std::vector<Disk> disks;
    const J all = parseJson(r.out);   // kept: the loop reads into it
    for (const J &b : all["blockdevices"].a) {
        Disk d;
        d.name = b["name"].str();
        d.path = b["path"].str().empty() ? "/dev/" + d.name : b["path"].str();
        d.size = b["size"].num();
        // Tests (root without pkexec, ZIRAH_PARTS_TEST=1): loop devices count as disks inside the computer
        const bool testLoop = b["type"].str() == "loop" && g_test;
        if (d.size == 0 || (b["type"].str() != "disk" && !testLoop)) continue;
        if (d.name.rfind("zram", 0) == 0 || d.name.find("boot") != std::string::npos || d.name.find("rpmb") != std::string::npos) continue;
        d.model = trim(b["model"].str());
        d.vendor = trim(b["vendor"].str());
        d.serial = trim(b["serial"].str());
        d.tran = b["tran"].str();
        d.removable = b["rm"].yes() || b["hotplug"].yes();
        d.readOnly = b["ro"].yes();
        d.rotational = b["rota"].yes();
        d.lastUsable = d.size;
        readTable(d);
        disks.push_back(d);
    }
    return disks;
}
Disk diskAt(const std::string &path)
{
    static const std::regex shape("^/dev/[A-Za-z0-9]+$");
    if (!std::regex_match(path, shape)) fail("That isn’t a disk’s name.");
    for (const Disk &d : listDisks())
        if (d.path == path) return d;
    fail(path + " isn’t a whole disk here.");
}
// Nothing on the disk is in use: an exclusive open fails while any of its
// partitions is mounted, swapped on or held by another device
bool inUse(const std::string &dev)
{
    const int fd = open(dev.c_str(), O_RDONLY | O_EXCL | O_CLOEXEC);
    if (fd < 0) return errno == EBUSY;
    close(fd);
    return false;
}

// Unallocated space: the gaps between partitions, to the disk's real end
struct Gap { u64 start, size; };
std::vector<Gap> gaps(const Disk &d)
{
    std::vector<Gap> out;
    if (d.pttype.empty() && d.parts.empty()) { out.push_back({MiB, roundDown(realEnd(d), MiB) - MiB}); return out; }
    const u64 end = d.pttype == "gpt" ? realEnd(d) : d.size;
    u64 at = std::max<u64>(d.firstUsable, MiB);
    for (const Part &p : d.parts) {
        const u64 from = roundUp(at, MiB);
        if (p.start > from && p.start - from >= kSmallestGap) out.push_back({from, roundDown(p.start - from, MiB)});
        at = std::max(at, p.start + p.size);
    }
    const u64 from = roundUp(at, MiB);
    if (end > from && end - from >= kSmallestGap) out.push_back({from, roundDown(end - from, MiB)});
    return out;
}
// The spare table isn't at the disk's end (Zirah copied onto a bigger disk)
bool misplaced(const Disk &d) { return d.pttype == "gpt" && d.lastUsable + 2 * MiB < realEnd(d); }
void relocateSpareTable(Disk &d)
{
    if (!misplaced(d)) return;
    const Result r = run({need("sfdisk", "fdisk"), "--no-reread", "--relocate", "gpt-bak-std", d.path});
    if (r.status != 0) fail("The disk’s spare partition table couldn’t be moved to its end (" + lastWords(r) + "). Nothing was changed.");
    readTable(d);
}

// ---- Windows ----

struct Windows
{
    bool found = false, bitlocker = false, hibernated = false, fastStartup = false, readable = false;
    std::string version, partition;
    u64 size = 0, used = 0, minKeep = 0;
    bool ntfsTools = false;
};

// The version Windows' kernel says it is (its PE version resource, "10.0.22631.4317")
std::string windowsVersion(const std::string &system32)
{
    const std::string kernel = findCi(system32, "ntoskrnl.exe");
    if (kernel.empty()) return "Windows";
    const std::string data = readFile(kernel, 64 << 20);
    const std::string key("P\0r\0o\0d\0u\0c\0t\0V\0e\0r\0s\0i\0o\0n\0\0\0", 30);
    size_t i = data.find(key);
    if (i == std::string::npos) return "Windows";
    i += key.size();
    while (i + 1 < data.size() && data[i] == 0 && data[i + 1] == 0) i += 2;
    std::string v;
    while (i + 1 < data.size() && data[i + 1] == 0 && data[i] != 0 && v.size() < 32) { v += data[i]; i += 2; }
    unsigned a = 0, b = 0, build = 0;
    if (std::sscanf(v.c_str(), "%u.%u.%u", &a, &b, &build) < 2) return "Windows";
    if (a == 10) return build >= 22000 ? "Windows 11" : "Windows 10";
    if (a == 6 && b == 3) return "Windows 8.1";
    if (a == 6 && b == 2) return "Windows 8";
    if (a == 6 && b == 1) return "Windows 7";
    return "Windows";
}

u64 ntfsMinimum(const std::string &dev)
{
    const std::string nr = tool("ntfsresize");
    if (nr.empty()) return 0;
    const Result r = run({nr, "--info", "--no-progress-bar", dev});
    std::smatch m;
    static const std::regex might("You might resize at ([0-9]+) bytes");
    const std::string all = r.out + r.err;
    if (std::regex_search(all, m, might)) return std::strtoull(m[1].str().c_str(), nullptr, 10);
    return 0;
}

// Windows on this disk, as the installer looks (its partitions mounted read-only, privately)
Windows inspectWindows(Disk &d)
{
    Windows w;
    w.ntfsTools = !tool("ntfsresize").empty();
    for (Part &p : d.parts) {
        if (p.fs == "BitLocker") {
            w.found = w.found || p.type == kMsData || p.type == "7";
            w.bitlocker = true;
            if (w.partition.empty() || p.size > w.size) { w.partition = p.path; w.size = p.size; }
            continue;
        }
        if (p.fs != "ntfs") continue;
        bool openHere = false;
        std::string dir;
        if (!p.mounts.empty()) dir = p.mounts.front();
        else {
            dir = newDir("ntfs-" + p.name);
            if (!mountNtfs(p.path, dir)) continue;
            openHere = true;
        }
        struct statvfs sv{};
        if (statvfs(dir.c_str(), &sv) == 0) p.used = (long long)((sv.f_blocks - sv.f_bfree) * sv.f_frsize);
        const std::string system32 = findPathCi(dir, {"Windows", "System32"});
        if (!system32.empty() && isDir(system32) && (w.partition.empty() || !w.readable)) {
            w.found = true;
            w.readable = true;
            w.partition = p.path;
            w.size = p.size;
            w.used = p.used > 0 ? u64(p.used) : 0;
            w.version = windowsVersion(system32);
            // A sleeping session in hiberfil.sys ("hibr"): hibernated, or shut down with Fast Startup
            const std::string hib = findCi(dir, "hiberfil.sys");
            if (!hib.empty() && lower(readFile(hib, 4)) == "hibr") {
                w.hibernated = true;
                w.fastStartup = w.version != "Windows 7" && w.version != "Windows";
            }
        }
        if (openHere) unmount(dir);
    }
    if (w.found && !w.bitlocker && !w.hibernated && w.readable) {
        // What Windows must keep: ntfsresize's smallest size (or what it uses) and room to breathe
        const u64 smallest = std::max(ntfsMinimum(w.partition), w.used);
        w.minKeep = std::min(w.size, roundUp(smallest + std::max(kWindowsBreathe, smallest / 10), MiB));
    } else {
        w.minKeep = w.size;
    }
    return w;
}

// ---- places: Disks' own, and their keys ----

struct Place { std::string uuid, name, kind; uid_t owner = 0; };
std::vector<Place> loadPlaces()
{
    std::vector<Place> out;
    const J all = parseJson(readFile(kPlacesFile, 1 << 20));
    for (const J &p : all["places"].a) {
        Place pl{lower(p["uuid"].str()), p["name"].str(), p["kind"].str(), uid_t(p["owner"].num())};
        if (!pl.uuid.empty() && !pl.name.empty()) out.push_back(pl);
    }
    return out;
}
// /var/lib/zirah/disk (and /var/lib/zirah, on a computer without it yet), root only
void makeDiskDir()
{
    mkdir("/var/lib/zirah", 0755);
    mkdir(kDiskDir, 0700);
}
void savePlaces(const std::vector<Place> &places)
{
    makeDiskDir();
    std::string s = "{\"places\":[";
    for (size_t i = 0; i < places.size(); ++i)
        s += std::string(i ? "," : "") + "{\"uuid\":" + q(places[i].uuid) + ",\"name\":" + q(places[i].name) + ",\"kind\":" + q(places[i].kind) +
             ",\"owner\":" + std::to_string(places[i].owner) + "}";
    s += "]}\n";
    if (!writeFile(kPlacesFile, s, 0600)) fail("Disks couldn’t write down its places (" + std::string(kPlacesFile) + ").");
}
std::string keyPath(const std::string &uuid) { return std::string(kKeysDir) + "/" + uuid + ".key"; }
std::string mapperFor(const std::string &uuid) { return "zirah-place-" + uuid.substr(0, 8); }

// A name for a place: shown in Files, and its folder there
std::string checkName(const std::string &name)
{
    const std::string n = trim(name);
    if (n.empty() || n.size() > 64) fail("Give the place a name of up to 40 letters.");
    if (n[0] == '.') fail("A name can’t start with a dot.");
    for (unsigned char c : n)
        if (c < 0x20 || c == '/' || c == '"' || c == '\\' || c == 0x7F) fail("A name can’t have / \\ or \" in it.");
    return n;
}

// ---- LUKS2, with libcryptsetup (which systemd already brings, loaded only for this) ----

struct PbkdfType { const char *type, *hash; uint32_t timeMs, iterations, maxMemoryKb, parallelThreads, flags; };
struct Luks2Params { const PbkdfType *pbkdf; const char *integrity; const void *integrityParams; size_t dataAlignment; const char *dataDevice; uint32_t sectorSize; const char *label, *subsystem; };
struct Crypt
{
    void *lib = nullptr;
    int (*init)(void **, const char *) = nullptr;
    int (*initByName)(void **, const char *) = nullptr;
    int (*format)(void *, const char *, const char *, const char *, const char *, const char *, size_t, void *) = nullptr;
    int (*load)(void *, const char *, void *) = nullptr;
    int (*addByVolumeKey)(void *, int, const char *, size_t, const char *, size_t) = nullptr;
    int (*activate)(void *, const char *, int, const char *, size_t, uint32_t) = nullptr;
    int (*activateByKey)(void *, const char *, const char *, size_t, uint32_t) = nullptr;
    int (*deactivate)(void *, const char *) = nullptr;
    int (*resize)(void *, const char *, uint64_t) = nullptr;
    void (*release)(void *) = nullptr;
    Crypt()
    {
        lib = dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
        if (!lib) fail("libcryptsetup isn’t on this system, so Disks can’t make or open an encrypted place.");
        *(void **)&init = dlsym(lib, "crypt_init");
        *(void **)&initByName = dlsym(lib, "crypt_init_by_name");
        *(void **)&format = dlsym(lib, "crypt_format");
        *(void **)&load = dlsym(lib, "crypt_load");
        *(void **)&addByVolumeKey = dlsym(lib, "crypt_keyslot_add_by_volume_key");
        *(void **)&activate = dlsym(lib, "crypt_activate_by_passphrase");
        *(void **)&activateByKey = dlsym(lib, "crypt_activate_by_volume_key");
        *(void **)&deactivate = dlsym(lib, "crypt_deactivate");
        *(void **)&resize = dlsym(lib, "crypt_resize");
        *(void **)&release = dlsym(lib, "crypt_free");
        if (!init || !initByName || !format || !load || !addByVolumeKey || !activate || !activateByKey || !deactivate || !resize || !release)
            fail("libcryptsetup on this system lacks what Disks needs.");
    }
    ~Crypt() { if (lib) dlclose(lib); }
    Crypt(const Crypt &) = delete;
    Crypt &operator=(const Crypt &) = delete;
};

// A new LUKS2 partition whose one key slot is `key` (random and long, so a
// quick PBKDF2 suffices, as systemd-repart does for key files), opened as `name`
void luksFormatOpen(const std::string &dev, const std::string &key, const std::string &label, const std::string &name)
{
    Crypt c;
    void *cd = nullptr;
    if (c.init(&cd, dev.c_str()) != 0) fail("The new part " + dev + " couldn’t be prepared for encryption.");
    PbkdfType pbkdf{"pbkdf2", "sha256", 0, 1000, 0, 0, 1u << 1 /* CRYPT_PBKDF_NO_BENCHMARK */};
    const std::string lb = firstBytes(label, 47);
    Luks2Params params{&pbkdf, nullptr, nullptr, 0, nullptr, 0, lb.c_str(), "zirah-place"};
    int r = c.format(cd, "LUKS2", "aes", "xts-plain64", nullptr, nullptr, 64, &params);
    if (r == 0) r = c.addByVolumeKey(cd, -1, nullptr, 0, key.data(), key.size()) >= 0 ? 0 : -1;
    if (r == 0) r = c.activate(cd, name.c_str(), -1, key.data(), key.size(), 0) >= 0 ? 0 : -1;
    c.release(cd);
    if (r != 0) fail("The new part couldn’t be encrypted (libcryptsetup said no).");
}
bool luksOpen(const std::string &dev, const std::string &key, const std::string &name)
{
    Crypt c;
    void *cd = nullptr;
    if (c.init(&cd, dev.c_str()) != 0) return false;
    bool ok = c.load(cd, "LUKS2", nullptr) == 0 && c.activate(cd, name.c_str(), -1, key.data(), key.size(), 0) >= 0;
    c.release(cd);
    return ok;
}
void luksClose(const std::string &name)
{
    Crypt c;
    void *cd = nullptr;
    if (c.initByName(&cd, name.c_str()) != 0) return;
    for (int i = 0; i < 20 && c.deactivate(cd, name.c_str()) == -EBUSY; ++i) usleep(250 * 1000);
    c.release(cd);
}
// An open LUKS device made as big as its partition now is. When its volume
// key sits in the kernel's keyring (LUKS2's way), libcryptsetup needs the key
// again for that: the management key's slot gives it.
bool luksGrow(const std::string &name, std::string &why)
{
    Crypt c;
    void *cd = nullptr;
    if (c.initByName(&cd, name.c_str()) != 0) { why = "libcryptsetup couldn’t find " + name; return false; }
    int r = c.resize(cd, name.c_str(), 0);
    if (r != 0) {
        std::string key = readFile(kManagementKey, 4096);
        while (!key.empty() && (key.back() == '\n' || key.back() == '\r')) key.pop_back();
        if (!key.empty() && c.activate(cd, nullptr, -1, key.data(), key.size(), 1u << 11 /* CRYPT_ACTIVATE_KEYRING_KEY */) >= 0)
            r = c.resize(cd, name.c_str(), 0);
        explicit_bzero(key.data(), key.size());
        if (r != 0) why = key.empty() ? "the disk’s management key isn’t here" : std::strerror(-r);
    }
    c.release(cd);
    return r == 0;
}

// ---- opening places ----

passwd *ownerOf(uid_t uid) { return getpwuid(uid); }
// /media/USER/NAME, where Files shows it
std::string placeDir(const Place &p)
{
    const passwd *pw = ownerOf(p.owner);
    if (!pw) fail("The place’s owner isn’t an account here any more.");
    mkdir("/media", 0755);
    const std::string mine = std::string("/media/") + pw->pw_name;
    if (!isDir(mine)) {
        mkdir(mine.c_str(), 0750);
        int c = chown(mine.c_str(), 0, pw->pw_gid);
        (void)c;
    }
    return mine + "/" + p.name;
}
// A place opened and mounted (nothing if it's open already). "" or why not.
std::string openPlace(const Place &p)
{
    char real[PATH_MAX];
    const std::string link = "/dev/disk/by-partuuid/" + p.uuid;
    if (!realpath(link.c_str(), real)) return "its disk isn’t here";
    std::string dev = real;
    if (p.kind == "zirah") {
        const std::string name = mapperFor(p.uuid);
        if (!exists("/dev/mapper/" + name)) {
            std::string key = readFile(keyPath(p.uuid), 4096);
            const bool ok = !key.empty() && luksOpen(dev, key, name);
            explicit_bzero(key.data(), key.size());
            if (!ok) return "its key didn’t open it";
            settle();
        }
        dev = "/dev/mapper/" + name;
    }
    const auto table = mountTable();
    if (!mountsOf(baseName(real), table).empty()) return {};
    const passwd *pw = ownerOf(p.owner);
    if (!pw) return "its owner isn’t an account here";
    const std::string dir = placeDir(p);
    mkdir(dir.c_str(), 0700);
    const unsigned long flags = MS_NOSUID | MS_NODEV | MS_RELATIME;
    int r;
    if (p.kind == "zirah") {
        r = mount(dev.c_str(), dir.c_str(), "ext4", flags, nullptr);
    } else {
        const std::string opts = "uid=" + std::to_string(pw->pw_uid) + ",gid=" + std::to_string(pw->pw_gid) + ",fmask=0133,dmask=0022,iocharset=utf8";
        r = mount(dev.c_str(), dir.c_str(), "exfat", flags, opts.c_str());
    }
    if (r != 0) { const std::string why = std::strerror(errno); rmdir(dir.c_str()); return "it didn’t mount (" + why + ")"; }
    // mkfs.ext4's (or e2fsck's) empty lost+found: root's, of no use to its owner; rmdir leaves one that holds anything
    if (p.kind == "zirah") rmdir((dir + "/lost+found").c_str());
    return {};
}

// ---- making parts ----

// A new partition at [start, start+size) in empty space; its path
Part newPartition(Disk &d, u64 start, u64 size, const std::string &type, const std::string &name)
{
    if (d.pttype != "gpt") fail("Disks makes new parts only on disks with a GPT partition table.");
    start = roundUp(start, MiB);
    size = roundDown(size, MiB);
    if (size < 64 * MiB) fail("That’s too little space for a place for files.");
    if (start + size > d.lastUsable) relocateSpareTable(d);
    if (start < d.firstUsable || start + size > d.lastUsable) fail("That space is outside the disk’s partition table.");
    for (const Part &p : d.parts)
        if (start < p.start + p.size && p.start < start + size) fail("That space isn’t empty: " + p.path + " is there.");
    const std::string script = "start=" + num(start / d.sector) + ", size=" + num(size / d.sector) + ", type=" + type +
                               ", name=\"" + firstChars(name, 36) + "\"\n";
    const Result r = run({need("sfdisk", "fdisk"), "--no-reread", "--append", d.path}, script);
    Disk after = d;
    readTable(after);
    const Part *made = nullptr;
    for (const Part &p : after.parts) if (p.start == start) made = &p;
    if (r.status != 0 || !made) fail("The new part couldn’t be added to the partition table (" + lastWords(r) + ").");
    Part part = *made;
    // sfdisk tells the kernel about it; if it couldn't (the disk is in use), partx does
    if (!exists("/sys/class/block/" + part.name)) run({need("partx", "util-linux"), "-a", "--nr", std::to_string(part.number), d.path});
    settle();
    for (int i = 0; i < 40 && !exists(part.path); ++i) usleep(250 * 1000);
    if (!exists(part.path)) fail("The new part was made, but " + part.path + " didn’t appear. Restart the computer, then try again.");
    d = after;
    return part;
}

void makePlaceInner(const Part &part, const std::string &kind, const std::string &name, uid_t owner);
// A place in a new partition: formatted, written down and opened. If that
// fails, the partition goes again, so no nameless part is left behind.
void makePlaceIn(const Disk &d, const Part &part, const std::string &kind, const std::string &name, uid_t owner)
{
    try {
        makePlaceInner(part, kind, name, owner);
    } catch (const Failure &) {
        luksClose(mapperFor(part.uuid));
        unlink(keyPath(part.uuid).c_str());
        run({need("sfdisk", "fdisk"), "--no-reread", "--delete", d.path, std::to_string(part.number)});
        run({need("partx", "util-linux"), "-d", "--nr", std::to_string(part.number), d.path});
        throw;
    }
}
void makePlaceInner(const Part &part, const std::string &kind, const std::string &name, uid_t owner)
{
    run({need("wipefs", "util-linux"), "-a", part.path});
    Place pl{part.uuid, name, kind, owner};
    const passwd *pw = ownerOf(owner);
    const std::string uid = std::to_string(pw ? pw->pw_uid : 0), gid = std::to_string(pw ? pw->pw_gid : 0);
    if (kind == "zirah") {
        unsigned char raw[48];
        if (getrandom(raw, sizeof raw, 0) != sizeof raw) fail("No random numbers for the place’s key.");
        static const char *hex = "0123456789abcdef";
        std::string key;
        for (unsigned char c : raw) { key += hex[c >> 4]; key += hex[c & 15]; }
        explicit_bzero(raw, sizeof raw);
        makeDiskDir();
        mkdir(kKeysDir, 0700);
        if (!writeFile(keyPath(part.uuid), key, 0400)) { explicit_bzero(key.data(), key.size()); fail("The place’s key couldn’t be kept."); }
        progress("format", 55, "Encrypting the new place");
        const std::string mapper = mapperFor(part.uuid);
        luksFormatOpen(part.path, key, name, mapper);
        explicit_bzero(key.data(), key.size());
        settle();
        progress("format", 70, "Making its file system");
        const Result r = run({need("mkfs.ext4", "e2fsprogs"), "-q", "-F", "-m", "0", "-L", firstBytes(name, 16),
                              "-E", "root_owner=" + uid + ":" + gid, "/dev/mapper/" + mapper});
        if (r.status != 0) { luksClose(mapper); fail("Its file system couldn’t be made (" + lastWords(r) + ")."); }
    } else {
        progress("format", 60, "Making its file system (exFAT)");
        const Result r = run({need("mkfs.exfat", "exfatprogs"), "-L", firstChars(name, 15), part.path});
        if (r.status != 0) fail("Its file system couldn’t be made (" + lastWords(r) + ").");
    }
    std::vector<Place> places = loadPlaces();
    places.erase(std::remove_if(places.begin(), places.end(), [&](const Place &p) { return p.uuid == pl.uuid; }), places.end());
    places.push_back(pl);
    savePlaces(places);
    settle();
    progress("open", 90, "Opening it in Files");
    const std::string why = openPlace(pl);
    if (!why.empty()) fail("The place is ready, but it couldn’t be opened: " + why + ".");
}

// The person who asked (pkexec says), who owns new places
uid_t caller()
{
    if (const char *who = std::getenv("PKEXEC_UID")) return uid_t(std::strtoul(who, nullptr, 10));
    return getuid();
}
void checkKind(const std::string &kind)
{
    if (kind != "zirah" && kind != "shared") fail("A place is “zirah” (encrypted, Zirah only) or “shared” (exFAT).");
}
// The name isn't taken: by another place of theirs, or by a drive open under /media/USER
void checkFree(const std::string &name, uid_t owner)
{
    for (const Place &p : loadPlaces())
        if (p.owner == owner && lower(p.name) == lower(name)) fail("There’s already a place called “" + name + "”.");
    if (const passwd *pw = ownerOf(owner)) {
        const std::string dir = std::string("/media/") + pw->pw_name + "/" + name;
        struct stat here{}, up{};
        if (stat(dir.c_str(), &here) == 0 && stat(dirName(dir).c_str(), &up) == 0 && (here.st_dev != up.st_dev || rmdir(dir.c_str()) != 0))
            fail("A drive called “" + name + "” is open now. Choose another name.");
    }
}
u64 bytesArg(const std::string &s)
{
    if (!std::regex_match(s, std::regex("^[0-9]{1,16}$"))) fail("A size must be a number of bytes.");
    return std::strtoull(s.c_str(), nullptr, 10);
}

// ---- Swap (0.9.6) ----
// Zirah's own swap part: Install Zirah makes it blank, right after Your
// files' room (install-helper.cpp), and notes its PARTUUID in the mark
// ("swap="). The first start writes that down here, once; from then on only
// this record counts. Every start encrypts the part with a new random key
// (plain dm-crypt: no header, the key only in memory), makes it swap and
// turns it on below zram's priority (100), so nothing in it survives a
// restart. The sealed command line's systemd.swap=no keeps every other swap
// off (fstab's, the GPT type's); this never looks beyond the disk Zirah runs
// from, and refuses a part where anything is found.
constexpr const char *kSwapFile = "/var/lib/zirah/disk/swap";
constexpr const char *kSwapTaken = "/var/lib/zirah/disk/swap-taken";
constexpr const char *kSwapOff = "/run/zirah-swap-off";   // why it stayed off this start (Disks shows it)
constexpr const char *kSwapLent = "/var/lib/zirah/disk/swap-lent";   // the part holds a lent desktop's space (src/lend)
// That there is a swap part, for the person's programs: Lend's sheet runs as the person and
// can't look in /var/lib/zirah/disk (0700), so a lent desktop's space would be "in memory"
// there though it lasts a restart (src/lend/client/lendinfo.cpp, lastsRestart)
constexpr const char *kSwapMark = "/run/zirah/lend-swap-part";
constexpr const char *kSwapName = "zirah-swap";
constexpr const char *kSwapDev = "/dev/mapper/zirah-swap";
constexpr int kSwapPriority = 10;
constexpr u64 kSwapLeast = 1'000'000'000ull;              // 1 GB, as Install Zirah and Disks count

struct SwapRecord { std::string uuid; u64 bytes = 0; };
SwapRecord loadSwap()
{
    SwapRecord r;
    const std::string t = readFile(kSwapFile, 4096);
    static const std::regex u("(^|\n)partuuid=([0-9a-f-]{36})(\n|$)"), b("(^|\n)bytes=([0-9]{1,20})(\n|$)");
    std::smatch m;
    if (std::regex_search(t, m, u)) r.uuid = m[2].str();
    if (std::regex_search(t, m, b)) r.bytes = std::strtoull(m[2].str().c_str(), nullptr, 10);
    if (r.uuid.empty() || r.bytes == 0) return {};
    return r;
}
void markSwap()
{
    mkdir("/run/zirah", 0755);
    writeFile(kSwapMark, "Zirah has its own swap part: a lent desktop's space lasts a restart (src/lend)\n", 0644);
}
void saveSwap(const SwapRecord &r)
{
    makeDiskDir();
    if (!writeFile(kSwapFile, "partuuid=" + r.uuid + "\nbytes=" + num(r.bytes) + "\n", 0600))
        fail("The swap part couldn’t be written down (" + std::string(kSwapFile) + ").");
    markSwap();
}

// The disk Zirah runs from (under /) and the part written down, if it's there
struct SwapHere { Disk disk; Part part; bool found = false; };
SwapHere swapHere(const SwapRecord &r)
{
    SwapHere h;
    std::set<std::string> parts, disks;
    under("/", parts, disks);
    if (disks.size() != 1 || r.uuid.empty()) return h;
    h.disk = diskAt(*disks.begin());
    for (const Part &p : h.disk.parts)
        if (p.uuid == r.uuid && !parts.count(p.path)) { h.part = p; h.found = true; }
    return h;
}

// How much of Zirah's swap is in use (bytes), or -1 while it's off
long long swapUsed()
{
    struct stat want{};
    if (stat(kSwapDev, &want) != 0 || !S_ISBLK(want.st_mode)) return -1;
    const std::string t = readFile("/proc/swaps", 1 << 16);
    size_t pos = t.find('\n');
    while (pos != std::string::npos && pos + 1 < t.size()) {
        const size_t nl = t.find('\n', pos + 1);
        const std::string line = t.substr(pos + 1, nl == std::string::npos ? std::string::npos : nl - pos - 1);
        pos = nl;
        std::vector<std::string> f;
        size_t a = line.find_first_not_of(" \t");
        while (a != std::string::npos) {
            const size_t b = line.find_first_of(" \t", a);
            f.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
            a = b == std::string::npos ? b : line.find_first_not_of(" \t", b);
        }
        struct stat st{};
        if (f.size() >= 4 && stat(f[0].c_str(), &st) == 0 && S_ISBLK(st.st_mode) && st.st_rdev == want.st_rdev)
            return std::strtoll(f[3].c_str(), nullptr, 10) * 1024;
    }
    return -1;
}
// A line of /proc/meminfo, in bytes
u64 memInfo(const char *key)
{
    const std::string m = readFile("/proc/meminfo", 16384);
    const size_t at = m.find(std::string("\n") + key + ":");
    return at == std::string::npos ? 0 : std::strtoull(m.c_str() + at + std::strlen(key) + 2, nullptr, 10) * 1024;
}


// ---- look ----

std::string partJson(const Part &p)
{
    std::string mounts = "[";
    for (size_t i = 0; i < p.mounts.size(); ++i) mounts += (i ? "," : "") + q(p.mounts[i]);
    mounts += "]";
    return "{\"path\":" + q(p.path) + ",\"number\":" + std::to_string(p.number) + ",\"start\":" + num(p.start) + ",\"size\":" + num(p.size) +
           ",\"type\":" + q(p.type) + ",\"label\":" + q(p.label) + ",\"uuid\":" + q(p.uuid) + ",\"fs\":" + q(p.fs) + ",\"fsLabel\":" + q(p.fsLabel) +
           ",\"used\":" + snum(p.used) + ",\"mounts\":" + mounts + ",\"role\":" + q(p.role) + ",\"slot\":" + q(p.slot) +
           ",\"version\":" + q(p.version) + ",\"running\":" + flag(p.running) + ",\"locked\":" + flag(p.locked) +
           ",\"encrypted\":" + flag(p.fs == "crypto_LUKS") + ",\"placeName\":" + q(p.placeName) + ",\"placeKind\":" + q(p.placeKind) + "}";
}

long long usedOf(const std::string &dir)
{
    struct statvfs sv{};
    if (statvfs(dir.c_str(), &sv) != 0) return -1;
    return (long long)((sv.f_blocks - sv.f_bfree) * sv.f_frsize);
}
// ext4 that isn't open: how full, from its superblock
long long ext4Used(const std::string &dev)
{
    const std::string de = tool("dumpe2fs");
    if (de.empty()) return -1;
    const Result r = run({de, "-h", dev});
    std::smatch m;
    u64 count = 0, freeB = 0, size = 0;
    if (std::regex_search(r.out, m, std::regex("Block count:\\s+([0-9]+)"))) count = std::strtoull(m[1].str().c_str(), nullptr, 10);
    if (std::regex_search(r.out, m, std::regex("Free blocks:\\s+([0-9]+)"))) freeB = std::strtoull(m[1].str().c_str(), nullptr, 10);
    if (std::regex_search(r.out, m, std::regex("Block size:\\s+([0-9]+)"))) size = std::strtoull(m[1].str().c_str(), nullptr, 10);
    return count && size && freeB <= count ? (long long)((count - freeB) * size) : -1;
}

// Your files' kind, as it's open at /: ext4, btrfs or xfs
std::string rootFs()
{
    struct statfs sf{};
    if (statfs("/", &sf) != 0) return {};
    switch (static_cast<unsigned long>(sf.f_type)) {
    case 0xEF53: return "ext4";
    case 0x9123683EUL: return "btrfs";
    case 0x58465342UL: return "xfs";
    default: return {};
    }
}

int look()
{
    privateMounts();
    std::set<std::string> bootParts, usrParts, usrDisks, rootParts, rootDisks;
    const std::set<std::string> boot = bootDisks(&bootParts);
    under("/usr", usrParts, usrDisks);
    under("/", rootParts, rootDisks);
    const auto table = mountTable();
    const std::vector<Place> places = loadPlaces();
    const SwapRecord swapRec = loadSwap();
    const long long swapInUse = swapUsed();
    std::string out = "{\"disks\":[";
    bool first = true;
    for (Disk &d : listDisks()) {
        const bool system = boot.count(d.path) > 0;
        // A disk without a partition table can still hold a file system (a "superfloppy" stick)
        if (d.pttype.empty() && d.parts.empty()) {
            Part whole;
            whole.path = d.path;
            whole.name = d.name;
            whole.size = d.size;
            probe(whole);
            if (!whole.fs.empty()) d.parts.push_back(whole);
        }
        bool zirah = false, hasNtfs = false, backup = false;
        int slots = 0;
        for (Part &p : d.parts) {
            if (p.fs.empty()) probe(p);
            p.mounts = mountsOf(p.name, table);
            if (p.fs == "ntfs" || p.fs == "BitLocker") hasNtfs = true;
            if (kUsrTypes.count(p.type)) zirah = true;
        }
        Windows w;
        if (hasNtfs) w = inspectWindows(d);
        for (Part &p : d.parts) {
            // What it is to Zirah
            if (p.type == kEsp || p.type == "ef") p.role = "esp";
            else if (p.type == kMsr) p.role = "msr";
            else if (p.type == kWinRe || p.type == "27") p.role = "winre";
            else if (p.type == kXbootldr) p.role = "zirah-boot";
            else if (kUsrTypes.count(p.type)) {
                p.role = "zirah";
                p.slot = ++slots == 1 ? "a" : "b";
                if (p.label.rfind("zirah_", 0) == 0) p.version = p.label.substr(sizeof("zirah_") - 1);
                p.running = usrParts.count(p.path) > 0;
            } else if (kUsrExtraTypes.count(p.type)) {
                p.role = "zirah";
                p.slot = slots <= 1 ? "a" : "b";
            } else if (rootParts.count(p.path) || (kRootTypes.count(p.type) && p.label == "zirah-data")) {
                p.role = "files";
                p.running = rootParts.count(p.path) > 0;
            } else if (system && !swapRec.uuid.empty() && p.uuid == swapRec.uuid) {
                // Zirah's own swap part (see "Swap"): how full while it's on
                p.role = "zirah-swap";
                p.running = swapInUse >= 0;
                p.used = swapInUse;
            } else if (p.type == kSwap || p.fs == "swap") p.role = "swap";
            else if (p.fs == "BitLocker") p.role = "bitlocker";
            else if (p.path == w.partition && w.found) p.role = "windows";
            else if (p.fs == "ntfs") p.role = "ntfs";
            else p.role = p.fs.empty() ? "other" : "data";
            for (const Place &pl : places)
                if (!p.uuid.empty() && pl.uuid == p.uuid) { p.role = "place"; p.placeName = pl.name; p.placeKind = pl.kind; }
            // Locked: start-up parts, Windows' own, Zirah's system, what's
            // in use that Disks can't close, and everything on a disk Zirah runs
            // from that isn't Your files or a place
            p.locked = p.role == "esp" || p.role == "msr" || p.role == "winre" || p.role == "zirah-boot" || p.role == "zirah" ||
                       p.role == "bitlocker" || (p.role == "swap" && !p.mounts.empty()) || bootParts.count(p.path) > 0 ||
                       (p.role == "files" && !p.running);
            if ((p.role == "files" && p.running) || p.role == "zirah-swap") p.locked = false;
            // Zirah's slot versions: the verity and signature parts share their usr's
            // How full
            if (p.used < 0) {
                if (p.role == "files" && p.running) p.used = usedOf("/");
                else if (!p.mounts.empty()) p.used = usedOf(p.mounts.front());
                else if (p.fs == "ext4" || p.fs == "ext3" || p.fs == "ext2") p.used = ext4Used(p.path);
                else if (p.fs == "vfat" || p.fs == "exfat") {
                    const std::string dir = newDir("look-" + p.name);
                    if (mountFs(p.path, dir, p.fs, true)) { p.used = usedOf(dir); unmount(dir); }
                }
            }
            for (const std::string &m : p.mounts)
                if (m != "/" && isDir(m + "/Zirah Backup")) backup = true;
        }
        // The verity and signature parts carry their usr's version
        std::string slotVersion[2];
        bool slotRunning[2] = {false, false};
        for (const Part &p : d.parts)
            if (p.role == "zirah" && kUsrTypes.count(p.type)) {
                const int i = p.slot == "a" ? 0 : 1;
                slotVersion[i] = p.label == "_empty" ? "" : p.version;
                slotRunning[i] = p.running;
            }
        for (Part &p : d.parts)
            if (p.role == "zirah") { const int i = p.slot == "a" ? 0 : 1; p.version = slotVersion[i]; p.running = slotRunning[i]; }

        std::string parts = "[", gapsJson = "[";
        for (size_t i = 0; i < d.parts.size(); ++i) parts += (i ? "," : "") + partJson(d.parts[i]);
        parts += "]";
        const std::vector<Gap> gs = gaps(d);
        for (size_t i = 0; i < gs.size(); ++i)
            gapsJson += std::string(i ? "," : "") + "{\"start\":" + num(gs[i].start) + ",\"size\":" + num(gs[i].size) +
                        ",\"beyondTable\":" + flag(d.pttype == "gpt" && gs[i].start + gs[i].size > d.lastUsable) + "}";
        gapsJson += "]";
        std::string win = "null";
        if (w.found)
            win = "{\"version\":" + q(w.version) + ",\"partition\":" + q(w.partition) + ",\"bitlocker\":" + flag(w.bitlocker) +
                  ",\"hibernated\":" + flag(w.hibernated) + ",\"fastStartup\":" + flag(w.fastStartup) + ",\"readable\":" + flag(w.readable) +
                  ",\"size\":" + num(w.size) + ",\"used\":" + num(w.used) + ",\"minKeep\":" + num(w.minKeep) + ",\"tools\":" + flag(w.ntfsTools) + "}";
        bool busy = false;
        for (const Part &p : d.parts) if (!p.mounts.empty()) busy = true;
        out += std::string(first ? "" : ",") + "{\"path\":" + q(d.path) + ",\"name\":" + q(d.name) + ",\"model\":" + q(d.model) +
               ",\"vendor\":" + q(d.vendor) + ",\"serial\":" + q(d.serial) + ",\"tran\":" + q(d.tran) + ",\"size\":" + num(d.size) +
               ",\"removable\":" + flag(d.removable) + ",\"rotational\":" + flag(d.rotational) + ",\"readOnly\":" + flag(d.readOnly) +
               ",\"pttype\":" + q(d.pttype) + ",\"system\":" + flag(system) + ",\"zirah\":" + flag(zirah) +
               ",\"stick\":" + flag(zirah && d.removable && !system) + ",\"inUse\":" + flag(busy) + ",\"backup\":" + flag(backup) +
               ",\"misplaced\":" + flag(misplaced(d)) + ",\"parts\":" + parts + ",\"gaps\":" + gapsJson + ",\"windows\":" + win + "}";
        first = false;
    }
    std::set<std::string> rp, rd;
    under("/", rp, rd);
    bool rootEncrypted = false;
    for (const std::string &p : rp) {
        Part x;
        x.path = p;
        probe(x);
        if (x.fs == "crypto_LUKS") rootEncrypted = true;
    }
    out += "],\"rootEncrypted\":" + flag(rootEncrypted) + ",\"rootFs\":" + q(rootFs()) + ",\"managed\":" + flag(exists(kManagementKey)) +
           ",\"swapOff\":" + q(trim(readFile(kSwapOff, 1024))) + "}";
    emit(out);
    return 0;
}

// ---- changes ----

int shrinkWindows(const std::string &diskPath, const std::string &partPath, const std::string &bytes)
{
    const u64 want = roundDown(bytesArg(bytes), MiB);
    progress("check", 1, "Looking at Windows");
    Disk d = diskAt(diskPath);
    privateMounts();
    const auto table = mountTable();
    for (Part &p : d.parts) { probe(p); p.mounts = mountsOf(p.name, table); }
    const Windows w = inspectWindows(d);
    if (!w.found) fail("Windows wasn’t found on this disk.");
    if (w.partition != partPath) fail("That isn’t Windows’ part.");
    if (w.bitlocker) fail("BitLocker is on. Turn it off in Windows first: a locked part can’t be made smaller.");
    if (w.hibernated) fail("Windows didn’t shut down fully (Fast Startup or hibernation). Start Windows, then hold Shift while you choose Shut down.");
    if (!w.readable) fail("Windows’ part couldn’t be read, so it isn’t touched.");
    const Part *win = nullptr;
    for (const Part &p : d.parts) if (p.path == partPath) win = &p;
    if (!win) fail("Windows’ part went missing.");
    if (!win->mounts.empty()) fail("Windows’ part is open (in Files). Close it there, then try again.");
    if (want >= win->size - 64 * MiB) fail("That isn’t smaller than Windows is now.");
    if (want < w.minKeep) fail("Windows needs to keep " + gb(w.minKeep) + ": its files and room to breathe.");
    const std::string nr = need("ntfsresize", "ntfs-3g");

    progress("check", 3, "Checking Windows’ part");
    Result r = run({nr, "--check", "--no-progress-bar", win->path});
    if (r.status != 0) fail("Windows’ part needs a check first (" + lastWords(r) + "). Start Windows, let it check the disk, shut it down fully, then try again. Nothing was changed.");
    r = run({nr, "--no-action", "--no-progress-bar", "--size", num(want), win->path}, "y\n");
    if (r.status != 0) fail("Windows can’t be made that small (" + lastWords(r) + "). Nothing was changed.");

    progress("move", 8, "Moving files from its end, inside Windows’ part");
    // ntfsresize's own percentages, while it moves what's near the end
    r = run({nr, "--size", num(want), win->path}, "y\n", [](const std::string &said) {
        const size_t at = said.rfind(" percent completed");
        if (at == std::string::npos) return;
        size_t s = at;
        while (s > 0 && (std::isdigit((unsigned char)said[s - 1]) || said[s - 1] == '.')) --s;
        const double pct = std::strtod(said.substr(s, at - s).c_str(), nullptr);
        progress("move", 8 + int(pct * 0.8), "Moving files from its end, inside Windows’ part");
    });
    if (r.status != 0) fail("Making Windows smaller failed: " + lastWords(r) + ". Windows checks its disk at its next start.");

    progress("table", 90, "Making the part smaller");
    // Then its partition, from the same start
    r = run({need("sfdisk", "fdisk"), "--no-reread", "-N", std::to_string(win->number), d.path}, "," + num(want / d.sector) + "\n");
    Disk after = d;
    readTable(after);
    const Part *now = nullptr;
    for (const Part &p : after.parts) if (p.number == win->number) now = &p;
    if (r.status != 0 || !now || now->start != win->start || now->size != want)
        fail("Windows was made smaller, but its part couldn’t follow (" + lastWords(r) + "). Windows still starts; nothing else was changed.");
    run({need("partx", "util-linux"), "-u", "--nr", std::to_string(win->number), d.path});
    settle();

    progress("recheck", 95, "Checking Windows’ part again");
    r = run({nr, "--check", "--no-progress-bar", win->path});
    if (r.status != 0) fail("Windows is smaller, but its check found something (" + lastWords(r) + "). Start Windows: it checks its disk itself.");
    progress("done", 100, "Windows is smaller");
    emit("{\"ok\":true,\"size\":" + num(want) + ",\"freed\":" + num(win->size - want) + "}");
    return 0;
}

int makePlace(const std::string &diskPath, const std::string &startArg, const std::string &bytes, const std::string &kind, const std::string &nameArg)
{
    checkKind(kind);
    const std::string name = checkName(nameArg);
    const uid_t owner = caller();
    checkFree(name, owner);
    progress("table", 5, "Adding the new part");
    Disk d = diskAt(diskPath);
    if (d.readOnly) fail("This disk is read-only.");
    const u64 start = bytesArg(startArg), size = bytesArg(bytes);
    // Only into empty space as Disks drew it
    bool fits = false;
    for (const Gap &g : gaps(d))
        if (start >= g.start && start + size <= g.start + g.size) fits = true;
    if (!fits) fail("That space isn’t empty any more. Look again.");
    const Part part = newPartition(d, start, size, kind == "zirah" ? kLinux : kMsData, name);
    makePlaceIn(d, part, kind, name, owner);
    progress("done", 100, "“" + name + "” is ready");
    emit("{\"ok\":true,\"path\":" + q(part.path) + "}");
    return 0;
}

// A disk inside the computer that Disks may give a new partition table
void checkWholeDisk(const Disk &d)
{
    if (bootDisks().count(d.path)) fail("Zirah runs from this disk; it can’t be erased while it runs.");
    if (d.removable) fail("Plugged-in drives are erased by Disks itself (through udisks2), not here.");
    if (d.readOnly) fail("This disk is read-only.");
}
void freshTable(Disk &d)
{
    const Result r = run({need("sfdisk", "fdisk"), "--no-reread", "--wipe", "always", d.path}, "label: gpt\n");
    readTable(d);
    if (r.status != 0 || d.pttype != "gpt") fail("The disk’s new partition table couldn’t be written (" + lastWords(r) + ").");
    settle();
}
void placesOnDisk(const Disk &d, const std::vector<Part> &parts)
{
    (void)d;
    std::vector<Place> places = loadPlaces();
    const size_t before = places.size();
    places.erase(std::remove_if(places.begin(), places.end(), [&](const Place &pl) {
                     for (const Part &p : parts)
                         if (p.uuid == pl.uuid) { unlink(keyPath(pl.uuid).c_str()); return true; }
                     return false;
                 }),
                 places.end());
    if (places.size() != before) savePlaces(places);
}
void layOut(Disk &d, const std::string &kind, const std::string &name, u64 firstSize, const std::string &name2, uid_t owner)
{
    const u64 start = MiB, end = roundDown(realEnd(d), MiB);
    if (name2.empty()) {
        const Part p = newPartition(d, start, end - start, kind == "zirah" ? kLinux : kMsData, name);
        makePlaceIn(d, p, kind, name, owner);
        return;
    }
    // Up to whole MiB: Disks' slider counts in GB (1 GB is 1,000,000,000
    // bytes). The second gets what's left: a few MiB of it go to the disk's
    // tables and alignment, so it may be that much under 1 GB.
    const u64 one = roundUp(firstSize, MiB);
    if (firstSize < 1'000'000'000ull || one + 1'000'000'000ull - 8 * MiB > end - start) fail("Each place needs at least 1 GB.");
    const Part a = newPartition(d, start, one, kind == "zirah" ? kLinux : kMsData, name);
    makePlaceIn(d, a, kind, name, owner);
    progress("table", 50, "Adding the second part");
    const Part b = newPartition(d, start + one, end - start - one, kind == "zirah" ? kLinux : kMsData, name2);
    makePlaceIn(d, b, kind, name2, owner);
}

int setUp(const std::vector<std::string> &a)
{
    if (a.size() != 4 && a.size() != 6) fail("set-up DISK zirah|shared NAME [BYTES NAME2]");
    checkKind(a[2]);
    const uid_t owner = caller();
    const std::string name = checkName(a[3]);
    checkFree(name, owner);
    std::string name2;
    u64 firstSize = 0;
    if (a.size() == 6) {
        firstSize = bytesArg(a[4]);
        name2 = checkName(a[5]);
        checkFree(name2, owner);
        if (lower(name2) == lower(name)) fail("Give the two places different names.");
    }
    progress("table", 5, "Looking at the disk");
    Disk d = diskAt(a[1]);
    checkWholeDisk(d);
    if (!d.parts.empty()) fail("This disk has parts on it. Erase it first.");
    Part whole;
    whole.path = d.path;
    probe(whole);
    if (!whole.fs.empty()) fail("This disk has a file system on it (" + whole.fs + "). Erase it first.");
    if (inUse(d.path)) fail("This disk is in use.");
    freshTable(d);
    layOut(d, a[2], name, firstSize, name2, owner);
    progress("done", 100, "The disk is ready");
    emit("{\"ok\":true}");
    return 0;
}

int erase(const std::string &diskPath, const std::string &kind, const std::string &nameArg)
{
    checkKind(kind);
    const uid_t owner = caller();
    const std::string name = checkName(nameArg);
    progress("close", 3, "Closing what’s open on it");
    Disk d = diskAt(diskPath);
    checkWholeDisk(d);
    // Close everything on it: mounts first, then what's built on its parts (LUKS)
    const auto table = mountTable();
    for (Part &p : d.parts) {
        p.mounts = mountsOf(p.name, table);
        std::vector<std::string> ms = p.mounts;
        std::sort(ms.begin(), ms.end(), [](const std::string &x, const std::string &y) { return x.size() > y.size(); });
        for (const std::string &m : ms) {
            if (umount2(m.c_str(), 0) != 0) fail(errno == EBUSY ? "An app is still using " + m + ". Close it, then try again." : "“" + m + "” couldn’t be closed.");
            if (m.rfind("/media/", 0) == 0) rmdir(m.c_str());
        }
        std::vector<std::string> hs;
        holders(p.name, hs);
        for (auto it = hs.rbegin(); it != hs.rend(); ++it)
            if (const std::string n = dmName(*it); !n.empty()) luksClose(n);
        if (p.type == kSwap) run({need("swapoff", "util-linux"), p.path});
    }
    if (inUse(d.path)) fail("Something still holds this disk open. Restart the computer, then try again.");
    // Its places are forgotten (and their keys), so nothing tries to open them
    placesOnDisk(d, d.parts);
    checkFree(name, owner);
    progress("erase", 20, "Erasing");
    const std::string wipefs = need("wipefs", "util-linux");
    for (const Part &p : d.parts) run({wipefs, "-a", p.path});
    run({wipefs, "-a", d.path});
    freshTable(d);
    layOut(d, kind, name, 0, {}, owner);
    progress("done", 100, "Erased; “" + name + "” is ready");
    emit("{\"ok\":true}");
    return 0;
}

int growFiles()
{
    progress("table", 3, "Looking at Your files");
    std::set<std::string> parts, disks;
    under("/", parts, disks);
    if (parts.size() != 1 || disks.size() != 1) fail("Your files isn’t on one partition of one disk here.");
    Disk d = diskAt(*disks.begin());
    if (d.pttype != "gpt") fail("Your files grows only on a disk with a GPT partition table.");
    auto findFiles = [&]() -> Part {
        for (const Part &p : d.parts) if (p.path == *parts.begin()) return p;
        fail("Your files’ part wasn’t found in the partition table.");
    };
    Part files = findFiles();
    // The spare table first: a copy onto a bigger disk leaves it where the old disk ended
    if (misplaced(d)) {
        progress("table", 8, "Moving the disk’s spare table to its end");
        relocateSpareTable(d);
        files = findFiles();
    }
    u64 next = d.lastUsable;
    for (const Part &p : d.parts) if (p.start > files.start) next = std::min(next, p.start);
    if (next < files.start + files.size + 64 * MiB) fail("There’s no empty space right after Your files.");
    const u64 old = files.size;

    progress("table", 20, "Growing the part");
    Result r = run({need("sfdisk", "fdisk"), "--no-reread", "-N", std::to_string(files.number), d.path}, ", +\n");
    readTable(d);
    files = findFiles();
    if (r.status != 0 || files.size <= old) fail("The part couldn’t grow (" + lastWords(r) + "). Nothing was changed.");
    run({need("partx", "util-linux"), "-u", "--nr", std::to_string(files.number), d.path});
    settle();
    const u64 kernel = std::strtoull(trim(readFile("/sys/class/block/" + files.name + "/size", 64)).c_str(), nullptr, 10) * 512;
    if (kernel != files.size) fail("The part grew on the disk, but Linux still sees the old size. Restart: it grows the rest at start-up.");

    const std::string dev = sourceOf("/");
    if (dev.rfind("/dev/mapper/", 0) == 0) {
        progress("lock", 45, "Growing its encryption");
        std::string why;
        if (!luksGrow(dev.substr(12), why)) fail("The part grew, but its encryption couldn’t follow (" + why + "). Restart: it grows the rest at start-up.");
    }
    progress("fs", 65, "Growing its file system");
    const std::string kind = rootFs();
    if (kind == "btrfs" || kind == "xfs") {
        // The file-system step alone (growfs.cpp): systemd-growfs would first resize the encryption
        // again, which luksGrow just did, and libcryptsetup refuses it there ("crypt_resize() of
        // /dev/vda9 failed: Operation not permitted" in the journal)
        const char *growfs = "/usr/libexec/zirah/zirah-growfs";
        if (access(growfs, X_OK) != 0) fail("zirah-growfs isn’t on this system. Restart: it grows the rest at start-up.");
        r = run({growfs, "/"});
    } else {
        r = run({need("resize2fs", "e2fsprogs"), dev});
    }
    if (r.status != 0) fail("The part grew, but its file system couldn’t follow (" + lastWords(r) + "). Restart: it grows the rest at start-up.");
    progress("done", 100, "Your files is " + gb(files.size));
    emit("{\"ok\":true,\"size\":" + num(files.size) + "}");
    return 0;
}

int restartToStick(const std::string &diskPath)
{
    Disk d = diskAt(diskPath);
    if (bootDisks().count(d.path)) fail("Zirah is running from that stick already.");
    if (!d.removable) fail("That isn’t a USB stick.");
    privateMounts();
    const Part *esp = nullptr;
    std::string loader;
    utsname u{};
    uname(&u);
    const std::string file = std::string(u.machine) == "aarch64" ? "BOOTAA64.EFI" : "BOOTX64.EFI";
    for (const Part &p : d.parts) {
        if (p.type != kEsp) continue;
        const std::string dir = newDir("esp");
        if (!mountFs(p.path, dir, "vfat", true)) continue;
        if (!findPathCi(dir, {"EFI", "BOOT", file}).empty()) { esp = &p; loader = "\\EFI\\BOOT\\" + file; }
        unmount(dir);
        if (esp) break;
    }
    if (!esp) fail("That stick has no start files for this computer.");
    const std::string eb = need("efibootmgr", "efibootmgr");
    // One entry of ours at a time
    Result r = run({eb});
    static const std::regex row("Boot([0-9A-Fa-f]{4})\\*? (.*)");
    for (size_t pos = 0; pos < r.out.size();) {
        size_t nl = r.out.find('\n', pos);
        if (nl == std::string::npos) nl = r.out.size();
        const std::string line = r.out.substr(pos, nl - pos);
        pos = nl + 1;
        std::smatch m;
        if (std::regex_search(line, m, row) && m[2].str().rfind(kStickEntry, 0) == 0) run({eb, "-q", "-b", m[1].str(), "-B"});
    }
    r = run({eb, "--create-only", "--disk", d.path, "--part", std::to_string(esp->number), "--label", kStickEntry, "--loader", loader});
    std::string number;
    for (size_t pos = 0; pos < r.out.size();) {
        size_t nl = r.out.find('\n', pos);
        if (nl == std::string::npos) nl = r.out.size();
        const std::string line = r.out.substr(pos, nl - pos);
        pos = nl + 1;
        std::smatch m;
        if (std::regex_search(line, m, row) && m[2].str().rfind(kStickEntry, 0) == 0) number = m[1].str();
    }
    if (r.status != 0 || number.empty()) fail("The computer’s start list couldn’t take the stick (" + lastWords(r) + "). Start from it with the computer’s start menu key instead.");
    r = run({eb, "-q", "--bootnext", number});
    if (r.status != 0) fail("The computer didn’t take “start from the stick next” (" + lastWords(r) + ").");
    emit("{\"ok\":true,\"entry\":" + q(number) + "}");
    return 0;
}

// Places Repair left to make: on the Zirah USB stick, Your files was made
// smaller and the freed space given a partition of its own (so systemd-repart
// at the start doesn't grow Your files back into it). Here, before anyone
// logs in, it gets its file system, its key and its place in Files.
void makePending()
{
    const std::string text = readFile(kPendingFile, 1 << 16);
    if (text.empty()) return;
    const J all = parseJson(text);
    const std::vector<Disk> disks = listDisks();
    for (const J &p : all["pending"].a) {
        const std::string uuid = lower(p["uuid"].str()), kind = p["kind"].str();
        const uid_t owner = uid_t(p["owner"].num());
        const Part *found = nullptr;
        for (const Disk &d : disks)
            for (const Part &x : d.parts)
                if (!uuid.empty() && x.uuid == uuid) found = &x;
        if (!found || (kind != "zirah" && kind != "shared")) {
            std::fprintf(stderr, "pending place %s: its partition isn’t there; left out\n", uuid.c_str());
            continue;
        }
        Part part = *found;
        probe(part);
        if (!part.fs.empty()) {
            std::fprintf(stderr, "pending place %s already holds %s; left alone\n", uuid.c_str(), part.fs.c_str());
            continue;
        }
        try {
            makePlaceInner(part, kind, checkName(p["name"].str()), owner);
        } catch (const Failure &f) {
            std::fprintf(stderr, "pending place %s: %s\n", uuid.c_str(), f.why.c_str());
        }
    }
    unlink(kPendingFile);
}

// The places Install Zirah's "Choose my own" made (see the top): once the
// first account exists, which owns them
void takeInstallerPlaces()
{
    if (exists(kInstallerPlacesTaken)) return;
    const std::string mark = readFile(kInstallMark, 4096);
    if (mark.find("\nplace=") == std::string::npos) return;
    // The first account (Welcome's: an administrator), not the guest
    uid_t owner = 0;
    setpwent();
    while (const passwd *pw = getpwent())
        if (pw->pw_uid >= 1000 && pw->pw_uid < 60000 && std::string(pw->pw_name) != "zirah-guest" && (!owner || pw->pw_uid < owner))
            owner = pw->pw_uid;
    endpwent();
    if (!owner) return;
    std::set<std::string> ours, disks;
    under("/", ours, disks);
    if (disks.size() != 1) return;
    const Disk d = diskAt(*disks.begin());
    std::vector<Place> places = loadPlaces();
    static const std::regex line("^place=([0-9a-f-]{36}) (zirah|shared) (.+)$");
    size_t pos = 0;
    while (pos < mark.size()) {
        size_t nl = mark.find('\n', pos);
        if (nl == std::string::npos) nl = mark.size();
        const std::string text = mark.substr(pos, nl - pos);
        pos = nl + 1;
        std::smatch m;
        if (!std::regex_match(text, m, line)) continue;
        const std::string uuid = m[1].str(), kind = m[2].str();
        std::string name;
        try { name = checkName(m[3].str()); } catch (const Failure &) { continue; }
        const Part *found = nullptr;
        for (const Part &p : d.parts)
            if (p.uuid == uuid) found = &p;
        bool known = false;
        for (const Place &pl : places) if (pl.uuid == uuid) known = true;
        if (!found || known) continue;
        Part part = *found;
        probe(part);
        try {
            if (kind == "shared" && part.fs == "exfat") {
                places.push_back({uuid, name, kind, owner});
                savePlaces(places);
            } else if (kind == "zirah" && part.fs.empty()) {
                makePlaceInner(part, kind, name, owner);
                places = loadPlaces();
            } else {
                std::fprintf(stderr, "Install Zirah’s place %s holds %s; left alone\n", name.c_str(), part.fs.empty() ? "nothing" : part.fs.c_str());
            }
        } catch (const Failure &f) {
            std::fprintf(stderr, "Install Zirah’s place %s: %s\n", name.c_str(), f.why.c_str());
        }
    }
    makeDiskDir();
    writeFile(kInstallerPlacesTaken, "taken\n", 0600);
}

// Install Zirah's swap part, from the mark: once, at the first start
void takeInstallerSwap()
{
    if (exists(kSwapTaken)) return;
    const std::string mark = readFile(kInstallMark, 4096);
    if (mark.empty()) return;   // not a start from a disk Install Zirah made
    static const std::regex line("(^|\n)swap=([0-9a-f-]{36})(\n|$)");
    std::smatch m;
    if (std::regex_search(mark, m, line) && loadSwap().uuid.empty()) {
        SwapRecord r{m[2].str(), 0};
        const SwapHere h = swapHere(r);
        if (h.found && h.part.type == kSwap) {
            r.bytes = h.part.size;
            saveSwap(r);
        } else {
            std::fprintf(stderr, "Install Zirah’s swap part %s isn’t a swap part on the disk Zirah runs from; left alone\n", r.uuid.c_str());
        }
    }
    makeDiskDir();
    writeFile(kSwapTaken, "taken\n", 0600);
}

// Why the part written down can't be used now ("" when it can)
std::string swapUnusable(const SwapHere &h, const SwapRecord &r)
{
    if (!h.found) return "it isn’t on the disk Zirah runs from";
    const Part &p = h.part;
    if (p.type != kSwap) return "it isn’t a swap part any more";
    if (p.size != r.bytes) return "its size isn’t the one written down";
    std::vector<std::string> on;
    holders(p.name, on);
    if (!on.empty()) return "something else uses it";
    if (!mountsOf(p.name, mountTable()).empty()) return "it’s open";
    // Blank, or what an earlier start's key left: nothing anything would find
    // -D: only what is in the part, not its entry in the partition table
    const Result b = run({need("blkid", "util-linux"), "-p", "-D", "-o", "export", p.path});
    if (b.status != 2) {
        std::string what = lastWords(b);
        const size_t t = b.out.find("TYPE=");
        if (t != std::string::npos) what = b.out.substr(t + 5, b.out.find('\n', t) - t - 5);
        return "something was found on it (" + what + ")";
    }
    return {};
}
// New swap's first MiB written blank, then checked: nothing anything would find
void blankSwap(const std::string &path)
{
    run({need("wipefs", "util-linux"), "-a", "-q", path});
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    bool ok = fd >= 0;
    if (ok) {
        const std::vector<char> zero(MiB, 0);
        ok = write(fd, zero.data(), zero.size()) == ssize_t(zero.size());
        ok = fsync(fd) == 0 && ok;
        close(fd);
    }
    if (!ok) fail("The swap part " + path + " couldn’t be written.");
}

// The made swap turned on (or the part closed again, and the reason given)
void turnSwapOn()
{
    if (swapon(kSwapDev, SWAP_FLAG_PREFER | ((kSwapPriority << SWAP_FLAG_PRIO_SHIFT) & SWAP_FLAG_PRIO_MASK)) != 0) {
        const int e = errno;
        luksClose(kSwapName);
        fail("The swap part couldn’t be turned on (" + std::string(std::strerror(e)) + ").");
    }
}

// The part encrypted with a new key (64 random bytes: AES-256 in XTS), made swap and, with
// `turnOn`, turned on. At start-up a unit of its own turns it on (swap-on,
// zirah-swap-on.service), outside zirah-swap.service's wall: Linux keeps the path swap was
// turned on by as it looked where that was done, and from inside the service's own copy of
// the mounts every other program read "/dm-6" in /proc/swaps, which isn't there (udisks
// warned about it at each change, the Acer's Console, 29 Dec 2026), and swapUsed() couldn't
// tell Zirah's swap was on. (A "+" step doesn't get out: systemd runs it in the namespace.)
struct PlainParams { const char *hash; uint64_t offset, skip, size; uint32_t sectorSize; };
void swapOn(const SwapHere &h, bool turnOn = true)
{
    {
        Crypt c;
        void *cd = nullptr;
        if (c.init(&cd, h.part.path.c_str()) != 0) fail("The swap part couldn’t be prepared for encryption.");
        PlainParams params{nullptr, 0, 0, 0, 4096};
        unsigned char key[64];
        int r = getrandom(key, sizeof key, 0) == ssize_t(sizeof key) ? 0 : -1;
        if (r == 0) r = c.format(cd, "PLAIN", "aes", "xts-plain64", nullptr, nullptr, sizeof key, &params);
        if (r == 0) r = c.activateByKey(cd, kSwapName, reinterpret_cast<const char *>(key), sizeof key, 0) >= 0 ? 0 : -1;
        explicit_bzero(key, sizeof key);
        c.release(cd);
        if (r != 0) fail("The swap part couldn’t be encrypted (libcryptsetup said no).");
    }
    for (int i = 0; i < 50 && !exists(kSwapDev); ++i) usleep(100 * 1000);
    const Result m = run({need("mkswap", "util-linux"), "-L", kSwapName, kSwapDev});
    if (m.status != 0) {
        luksClose(kSwapName);
        fail("The swap part couldn’t be made swap (" + lastWords(m) + ").");
    }
    if (turnOn) turnSwapOn();
}
void swapOff()
{
    if (exists(kSwapDev) && swapoff(kSwapDev) != 0 && errno != EINVAL) {
        const int e = errno;
        fail("The swap part couldn’t be turned off (" + std::string(std::strerror(e)) + ").");
    }
    settle();   // udev looks at it once more after swapoff
    luksClose(kSwapName);
}

// The kernel's entry for a part taken off the table. Right after the swap is
// closed, udev may still be looking at the part: partx is then refused, so try
// again for a few seconds (QEMU, 22 Dec: once was not enough)
void partOut(const std::string &px, const Disk &d, const Part &p)
{
    for (int i = 0; i < 20; ++i) {
        settle();
        run({px, "-d", "--nr", std::to_string(p.number), d.path});
        if (!exists("/sys/class/block/" + p.name)) return;
        usleep(250 * 1000);
    }
}

int swapStart()
{
    unlink(kSwapOff);
    takeInstallerSwap();
    const SwapRecord r = loadSwap();
    if (r.uuid.empty()) { unlink(kSwapMark); emit("{\"ok\":true,\"swap\":false}"); return 0; }
    markSwap();
    if (exists(kSwapLent)) {
        // Someone's space while this computer is lent (zirah-lendd): never
        // swap over it; it's swap again once the owner throws it away
        writeFile(kSwapOff, "it holds the space of someone this computer is lent to\n", 0644);
        emit("{\"ok\":true,\"swap\":false,\"lent\":true}");
        return 0;
    }
    if (swapUsed() >= 0) { emit("{\"ok\":true,\"swap\":true}"); return 0; }
    if (exists(kSwapDev)) luksClose(kSwapName);   // left open by a start that stopped half-way
    const SwapHere h = swapHere(r);
    const std::string why = swapUnusable(h, r);
    if (!why.empty()) {
        writeFile(kSwapOff, why + "\n", 0644);
        fail("Zirah’s swap part stays off: " + why + ".");
    }
    try {
        swapOn(h, false);   // turned on by swap-on
    } catch (const Failure &f) {
        writeFile(kSwapOff, f.why + "\n", 0644);
        throw;
    }
    emit("{\"ok\":true,\"swap\":\"made\"}");
    return 0;
}
// After swap-start, in the host's own mounts (zirah-swap.service's ExecStartPost=+): the swap
// that swap-start made, turned on. Nothing to do when it made none, or it's on already.
int swapOnStep()
{
    if (!exists(kSwapDev) || swapUsed() >= 0) { emit("{\"ok\":true}"); return 0; }
    try {
        turnSwapOn();
    } catch (const Failure &f) {
        writeFile(kSwapOff, f.why + "\n", 0644);
        throw;
    }
    emit("{\"ok\":true,\"swap\":true}");
    return 0;
}
int swapStop()
{
    swapOff();
    emit("{\"ok\":true}");
    return 0;
}

int swapSize(const std::string &bytesText)
{
    const u64 want = bytesArg(bytesText);
    if (want != 0 && want < kSwapLeast) fail("A swap part needs at least 1 GB, or none.");
    progress("check", 5, "Looking at the swap part");
    SwapRecord r = loadSwap();
    if (r.uuid.empty()) fail("Zirah has no swap part of its own here.");
    if (exists(kSwapLent)) fail("The swap part holds the space of someone this computer is lent to. Take the computer back first. Nothing was changed.");
    SwapHere h = swapHere(r);
    if (!h.found || h.part.type != kSwap) fail("Zirah’s swap part isn’t on the disk Zirah runs from.");
    Disk &d = h.disk;
    const Part p = h.part;
    // Its end stays: the start moves, into empty space before it or away from it
    const u64 end = p.start + p.size;
    u64 before = d.firstUsable;
    for (const Part &o : d.parts)
        if (o.start + o.size <= p.start) before = std::max(before, o.start + o.size);
    before = roundUp(before, MiB);
    const u64 bytes = roundUp(want, MiB);
    if (want && (end < bytes || end - bytes < before)) fail("The swap part can be at most " + gb(end - before) + " here. Nothing was changed.");
    const u64 start = want ? roundDown(end - bytes, MiB) : 0;
    if (want && start == p.start) { emit("{\"ok\":true,\"size\":" + num(p.size) + "}"); return 0; }

    // Off: what's in it goes back into memory, if it fits
    const long long used = swapUsed();
    if (used > 0 && u64(used) + 256 * MiB > memInfo("MemAvailable"))
        fail("What’s in the swap part doesn’t fit in memory just now. Close a few apps, then try again. Nothing was changed.");
    progress("off", 15, "Moving what’s in it back into memory");
    swapOff();
    if (exists(kSwapDev)) fail("The swap part couldn’t be closed. Restart, then try again.");

    const std::string sf = need("sfdisk", "fdisk"), px = need("partx", "util-linux"), nr = std::to_string(p.number);
    if (want == 0) {
        progress("table", 60, "Removing the part");
        const Result t = run({sf, "--no-reread", "--delete", d.path, nr});
        readTable(d);
        for (const Part &o : d.parts)
            if (o.uuid == r.uuid) fail("The swap part couldn’t be removed (" + lastWords(t) + "). Restart to use it again.");
        partOut(px, d, p);
        unlink(kSwapFile);   // swap-taken stays: the mark's line is never read again
        unlink(kSwapMark);
        progress("done", 100, "The swap part is gone");
        emit("{\"ok\":true,\"size\":0}");
        return 0;
    }
    progress("table", 45, "Changing the part’s size");
    const Result t = run({sf, "--no-reread", "-N", nr, d.path}, num(start / d.sector) + "," + num((end - start) / d.sector) + "\n");
    readTable(d);
    const Part *now = nullptr;
    for (const Part &o : d.parts) if (o.uuid == r.uuid) now = &o;
    if (!now || now->start != start || now->size != end - start || now->type != kSwap)
        fail("The swap part’s size couldn’t be changed (" + lastWords(t) + "). Restart to use it again.");
    // Linux's idea of it: a partition's start can't change in place, so out and in again
    partOut(px, d, p);
    run({px, "-a", "--nr", nr, d.path});
    settle();
    for (int i = 0; i < 40 && !exists(now->path); ++i) usleep(250 * 1000);
    const u64 kStart = std::strtoull(trim(readFile("/sys/class/block/" + now->name + "/start", 64)).c_str(), nullptr, 10) * 512;
    const u64 kSize = std::strtoull(trim(readFile("/sys/class/block/" + now->name + "/size", 64)).c_str(), nullptr, 10) * 512;
    if (kStart != now->start || kSize != now->size) fail("The part changed on the disk, but Linux still sees it as it was. Restart to use it again.");
    r.bytes = now->size;
    saveSwap(r);
    progress("blank", 70, "Making it blank");
    blankSwap(now->path);
    progress("on", 85, "Turning it on");
    h = swapHere(r);
    const std::string why = swapUnusable(h, r);
    if (!why.empty()) fail("The swap part changed, but it stays off: " + why + ".");
    swapOn(h);
    progress("done", 100, "The swap part is " + gb(r.bytes));
    emit("{\"ok\":true,\"size\":" + num(r.bytes) + "}");
    return 0;
}

// ---- A lent desktop's space (src/lend) ----
constexpr const char *kLendName = "zirah-lend";
constexpr const char *kLendDev = "/dev/mapper/zirah-lend";
constexpr const char *kLendKept = "/var/lib/zirah/lend/kept/";
constexpr u64 kLendHeader = 32 * MiB;   // LUKS2's two headers and key slots are in the first 16 MiB

// The key: exactly 64 bytes on standard input
std::string lendKey()
{
    std::string key(64, '\0');
    size_t got = 0;
    while (got < key.size()) {
        const ssize_t n = read(0, key.data() + got, key.size() - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        got += size_t(n);
    }
    char extra;
    if (got != key.size() || read(0, &extra, 1) != 0) {
        explicit_bzero(key.data(), key.size());
        fail("The space’s key must be 64 bytes on standard input.");
    }
    return key;
}
// FILE: a plain path under the kept desktops' folder, no ".." and no links on the way
std::string lendFile(const std::string &path)
{
    if (path.rfind(kLendKept, 0) != 0 || path.find("/../") != std::string::npos || path.find("/./") != std::string::npos
        || path.size() > 200 || path.back() == '/')
        fail("A kept desktop lives in " + std::string(kLendKept) + ".");
    for (size_t at = std::string(kLendKept).size(); ; ) {
        const size_t slash = path.find('/', at);
        const std::string upTo = slash == std::string::npos ? path : path.substr(0, slash);
        struct stat st{};
        if (lstat(upTo.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) fail("A kept desktop’s path can’t go through a link.");
        if (slash == std::string::npos) break;
        at = slash + 1;
    }
    return path;
}
// The swap part, found as swap-start finds it
std::string lendPart()
{
    const SwapRecord r = loadSwap();
    if (r.uuid.empty()) fail("Zirah has no swap part of its own here.");
    const SwapHere h = swapHere(r);
    if (!h.found || h.part.type != kSwap) fail("Zirah’s swap part isn’t on the disk Zirah runs from.");
    if (!mountsOf(h.part.name, mountTable()).empty()) fail("Zirah’s swap part is open.");
    return h.part.path;
}
// The first 32 MiB written blank: LUKS2's headers and key slots, so nothing can be opened again
void lendBlank(const std::string &path)
{
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    bool ok = fd >= 0;
    if (ok) {
        const std::vector<char> zero(MiB, 0);
        for (u64 done = 0; ok && done < kLendHeader; done += MiB) ok = write(fd, zero.data(), zero.size()) == ssize_t(zero.size());
        ok = fsync(fd) == 0 && ok;
        close(fd);
    }
    if (!ok) fail("The space’s header couldn’t be wiped (" + path + ").");
}

int lendSpaceMake(const std::vector<std::string> &a)
{
    std::string key = lendKey();
    std::string dev;
    if (a.size() == 3) {
        dev = lendFile(a[1]);
        const u64 bytes = bytesArg(a[2]);
        if (bytes < 2 * GiB) fail("A kept desktop needs at least 2 GB.");
        const int fd = open(dev.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) fail("The kept desktop’s file couldn’t be made (" + std::string(std::strerror(errno)) + ").");
        const bool sized = ftruncate(fd, off_t(bytes)) == 0;   // sparse: it takes room only as it fills
        close(fd);
        if (!sized) { unlink(dev.c_str()); fail("The kept desktop’s file couldn’t be made that big."); }
    } else {
        dev = lendPart();
        // Off first: what's in it goes back into memory, if it fits (the
        // borrower's space is then in memory only, which the service says)
        const long long used = swapUsed();
        if (used > 0 && u64(used) + 256 * MiB > memInfo("MemAvailable"))
            fail("What’s in the swap part doesn’t fit in memory just now.");
        progress("off", 10, "Moving what’s in the swap part back into memory");
        swapOff();
        if (exists(kSwapDev)) fail("The swap part couldn’t be closed.");
        // Written down before anything is changed: from here on, a start
        // leaves the part to zirah-lendd, which finishes or wipes it
        makeDiskDir();
        if (!writeFile(kSwapLent, "lent\n", 0600)) fail("The lent mark couldn’t be written.");
        run({need("wipefs", "util-linux"), "-a", "-q", dev});
    }
    if (exists(kLendDev)) luksClose(kLendName);
    progress("encrypt", 40, "Encrypting the space with a key of its own");
    try {
        luksFormatOpen(dev, key, "Lent space", kLendName);
    } catch (const Failure &) {
        explicit_bzero(key.data(), key.size());
        if (a.size() == 3) unlink(dev.c_str());
        throw;
    }
    explicit_bzero(key.data(), key.size());
    for (int i = 0; i < 50 && !exists(kLendDev); ++i) usleep(100 * 1000);
    progress("format", 70, "Making its file system");
    const Result m = run({need("mkfs.ext4", "e2fsprogs"), "-q", "-F", "-m", "0", "-L", "zirah-lend", "-E", "root_owner=0:0", kLendDev});
    if (m.status != 0) {
        luksClose(kLendName);
        fail("The space’s file system couldn’t be made (" + lastWords(m) + ").");
    }
    const int fd = open(kLendDev, O_RDONLY | O_CLOEXEC);
    off_t size = fd >= 0 ? lseek(fd, 0, SEEK_END) : 0;
    if (fd >= 0) close(fd);
    emit("{\"ok\":true,\"device\":" + q(kLendDev) + ",\"bytes\":" + num(u64(size > 0 ? size : 0)) + "}");
    return 0;
}

int lendSpaceOpen(const std::vector<std::string> &a)
{
    std::string key = lendKey();
    std::string dev;
    if (a.size() == 2) {
        dev = lendFile(a[1]);
    } else {
        if (!exists(kSwapLent)) { explicit_bzero(key.data(), key.size()); fail("The swap part doesn’t hold a lent space."); }
        if (swapUsed() >= 0) swapOff();   // (a start before the mark was read: never swap over it)
        dev = lendPart();
    }
    if (exists(kLendDev)) luksClose(kLendName);
    const bool ok = luksOpen(dev, key, kLendName);
    explicit_bzero(key.data(), key.size());
    if (!ok) fail("The space couldn’t be opened with its key.");
    for (int i = 0; i < 50 && !exists(kLendDev); ++i) usleep(100 * 1000);
    emit("{\"ok\":true,\"device\":" + q(kLendDev) + "}");
    return 0;
}

int lendSpaceClose()
{
    // Nothing may still be mounted from it (mountinfo's "major:minor" field)
    struct stat st{};
    if (stat(kLendDev, &st) == 0) {
        const std::string mm = " " + std::to_string(major(st.st_rdev)) + ":" + std::to_string(minor(st.st_rdev)) + " ";
        if (readFile("/proc/self/mountinfo").find(mm) != std::string::npos) fail("The space is still open in a folder.");
    }
    settle();
    luksClose(kLendName);
    if (exists(kLendDev)) fail("The space couldn’t be closed.");
    emit("{\"ok\":true}");
    return 0;
}

int lendSpaceWipe(const std::vector<std::string> &a)
{
    if (exists(kLendDev)) {
        settle();
        luksClose(kLendName);
        if (exists(kLendDev)) fail("The space is still open, so it couldn’t be wiped.");
    }
    if (a.size() == 2) {
        const std::string file = lendFile(a[1]);
        struct stat st{};
        if (lstat(file.c_str(), &st) == 0) {
            if (!S_ISREG(st.st_mode)) fail("A kept desktop is a plain file.");
            lendBlank(file);
            unlink(file.c_str());
        }
        emit("{\"ok\":true}");
        return 0;
    }
    if (!exists(kSwapLent)) { emit("{\"ok\":true,\"swap\":false}"); return 0; }
    const std::string dev = lendPart();
    progress("wipe", 30, "Destroying the space’s key");
    lendBlank(dev);
    blankSwap(dev);
    unlink(kSwapLent);
    progress("swap", 70, "Making it swap again");
    return swapStart();
}

int openPlaces()
{
    makePending();
    takeInstallerPlaces();
    for (const Place &p : loadPlaces()) {
        const std::string why = openPlace(p);
        if (!why.empty()) std::fprintf(stderr, "%s: %s\n", p.name.c_str(), why.c_str());
    }
    return 0;
}

}   // namespace

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    umask(022);
    std::vector<std::string> a(argv + 1, argv + argc);
    g_test = std::getenv("ZIRAH_PARTS_TEST") && !std::getenv("PKEXEC_UID") && getuid() == 0;
    if (geteuid() != 0) { std::fprintf(stderr, "zirah-parts-helper runs as root (through pkexec).\n"); return 3; }
    int code = 0;
    try {
        if (a.size() == 1 && a[0] == "look") code = look();
        else if (a.size() == 4 && a[0] == "shrink-windows") code = shrinkWindows(a[1], a[2], a[3]);
        else if (a.size() == 6 && a[0] == "make-place") code = makePlace(a[1], a[2], a[3], a[4], a[5]);
        else if (!a.empty() && a[0] == "set-up") code = setUp(a);
        else if (a.size() == 4 && a[0] == "erase") code = erase(a[1], a[2], a[3]);
        else if (a.size() == 1 && a[0] == "grow-files") code = growFiles();
        else if (a.size() == 2 && a[0] == "restart-to-stick") code = restartToStick(a[1]);
        else if (a.size() == 1 && a[0] == "open-places") code = openPlaces();
        else if (a.size() == 1 && a[0] == "swap-start") code = swapStart();
        else if (a.size() == 1 && a[0] == "swap-on") code = swapOnStep();
        else if (a.size() == 1 && a[0] == "swap-stop") code = swapStop();
        else if (a.size() == 2 && a[0] == "swap-size") code = swapSize(a[1]);
        else if (!a.empty() && a[0].rfind("lend-space-", 0) == 0) {
            // Only zirah-lendd, as root itself: never through pkexec (no polkit action)
            if (std::getenv("PKEXEC_UID") || getuid() != 0) fail("Only Zirah’s lending service makes a lent space.");
            if (a[0] == "lend-space-make" && (a.size() == 1 || a.size() == 3)) code = lendSpaceMake(a);
            else if (a[0] == "lend-space-open" && a.size() <= 2) code = lendSpaceOpen(a);
            else if (a[0] == "lend-space-close" && a.size() == 1) code = lendSpaceClose();
            else if (a[0] == "lend-space-wipe" && a.size() <= 2) code = lendSpaceWipe(a);
            else fail("lend-space-make [FILE BYTES] | lend-space-open [FILE] | lend-space-close | lend-space-wipe [FILE]");
        }
        else {
            std::fprintf(stderr, "zirah-parts-helper look | shrink-windows DISK PART BYTES | make-place DISK START BYTES zirah|shared NAME |\n"
                                 "  set-up DISK zirah|shared NAME [BYTES NAME2] | erase DISK zirah|shared NAME | grow-files |\n"
                                 "  restart-to-stick DISK | open-places | swap-start | swap-on | swap-stop | swap-size BYTES\n");
            code = 2;
        }
    } catch (const Failure &f) {
        emit("{\"error\":" + q(f.why) + "}");
        code = 1;
    }
    cleanUp();
    return code;
}
