// zirah-install-helper: puts Zirah from the install stick onto a computer's
// disk, for Install Zirah (src/install-zirah). Root, through pkexec only
// (polkit actions org.zirah.installsystem.*: an administrator's password on
// an installed Zirah; the live stick's own rule lets its person in without one).
// C++ without Qt, like the other helpers. Everything it prints is JSON, one
// object or array per line, on standard output:
//
//   list-disks
//       [{ path, model, size, removable, isBootDisk, partitions:[{ path, fs, label, size, used }],
//          windows:{ found, version, bitlocker, hibernated, fastStartup, … }, freeBytes,
//          canInstall, canInstallBeside, minBytes, … }]
//   install DISK erase|beside BYTES_FOR_ZIRAH MOKCODE [carry]
//       {"stage":"prepare|copy|check|bootsetup|done","pct":N,"stagePct":N,"message":"…"} lines,
//       then {"ok":true} or {"error":"…"}. Standard input (every install
//       reads it, so give it one, even empty): "swap=BYTES", the swap part's
//       size (0: none; at most Zirah's choice: see swapChoice), then the
//       carry lines; without it, Zirah's choice.
//   install DISK own 0 MOKCODE [carry]
//       "Choose my own" (0.9.6): the same lines, with the parts as the
//       person chose them, on standard input ("key=value" lines, before
//       any carry lines):
//         remove=N               partition N goes (with Windows go its
//                                reserved part and Recovery; a start-up
//                                partition only when nothing else stays)
//         shrink=N BYTES         Windows' partition N made BYTES big
//         room=BYTES             Zirah's room: the empty piece, after the
//                                above, that holds this byte of the disk
//         format=ext4|btrfs|xfs  Your files' kind
//         files=BYTES            its size (0, or none: all the room left)
//         swap=BYTES             the swap part's size (0: none; any size
//                                that leaves Your files its least; without
//                                it, Zirah's choice), before the places
//         place=zirah|shared BYTES NAME
//                                an extra place at the room's end: shared
//                                (exFAT, made now) or Zirah only (blank
//                                now; encrypted once the first account
//                                exists, zirah-parts-helper open-places)
//       Zirah's parts are laid out in the room in order (its start-up
//       partition when it needs one, copy A, copy B), Your files after them
//       (made at the first start, as the mark says: see installOwn), the
//       places at the room's end. A disk with no partitions gets a GPT.

//       "carry": what was picked on the stick goes to the computer, so its
//       first start doesn't ask again (Welcome's "Starting from the USB
//       stick", Try Zirah). Standard input, "key=value" lines: language=de_DE,
//       keyboard=de, variant=nodeadkeys, timezone=Europe/Berlin and wifi=NAME
//       (a network the stick knows; its password is read here, as root, from
//       the stick's /var/lib/iwd). Each is checked; one that isn't known is
//       left out, the rest go. See writeCarry() for the file it becomes; the
//       final line then says "carried":[…] and, for the network, "wifi":NAME.
//       On the install stick an install also takes along the check of this
//       computer Zirah Doctor kept there ("Will Zirah work on this computer?",
//       /var/lib/zirah/checks/<id>.json) and an add-on tried with it from the
//       stick (NVIDIA's), when the start-up partition has room: see writeCheck().
//       "carried" then says "check" and "addon:NAME" (or "addon-later:NAME").
//   check
//       On the install stick: {"check":{…}}, the report Zirah Doctor kept of
//       this computer, or {"check":null}. Install Zirah shows it before installing.
//   repair DISK [MOKCODE]
//       the same lines: Zirah's system written again from the stick, files kept
//   copy-files DISK PARTITION
//       Repair's "Copy your files": everyone's home folder from the Zirah on
//       DISK, copied into a new folder on PARTITION (a drive plugged in for
//       it). Standard input: the disk's recovery key or start-up password,
//       which opens the encrypted data partition read-only and is never kept.
//       Lines {"stage":"unlock|measure|copy|done",…}, then {"ok":true,"files":N,
//       "bytes":N,"skipped":N,"folder":"…"} or {"error":"…","kind":"wrongkey"|…}
//   files-room DISK
//       Repair's "Make Your files smaller" (what Disks' "Make smaller…" sends
//       people to): how small Your files on DISK may become. Standard input:
//       the key, as for copy-files; opened read-only. {"ok":true,"size":N,
//       "used":N,"min":N,"max":N,"names":[…]} (bytes; names: places it has)
//   shrink-files DISK BYTES zirah|shared NAME
//       Your files made BYTES big (its file system, then its partition), and
//       the freed space given a partition of its own at once, so the installed
//       Zirah's systemd-repart doesn't grow Your files back into it at the
//       next start. That Zirah makes it a place for files called NAME before
//       anyone logs in (zirah-parts-helper open-places, from the note this
//       leaves in /var/lib/zirah/disk/pending.json). Standard input: the key.
//       Lines {"stage":"unlock|check|shrink|table|done",…}, then {"ok":true}
//
// Every final line (install, repair) also says what happened to Zirah's
// Secure Boot key: "mok":"queued" (MokManager asks at the next start),
// "enrolled" (already trusted), "none" (no Secure Boot here) or "nokey".
//
// The disk, as docs/design.md "Install and updates" and the sealed-system
// contract lay it out (GPT): the ESP (1 GiB, or Windows' own beside Windows,
// with a 1 GiB XBOOTLDR "zirah-boot" when it's too small for Zirah's start
// files), Zirah A (usr "zirah_<version>" with "_verity" and "_verity_sig",
// copied block for block from the stick, keeping their partition UUIDs, which
// the start files find them by) and B (the same three, empty, labelled
// "_empty", for the first update). The data partition is not made here: the
// installed computer's first start makes it (systemd-repart, encrypted, as
// the mark on the start-up partition, /loader/zirah/installed, asks; the
// USB stick has none and stays unencrypted).
//
// Safety first. It refuses the disk Zirah runs from, any disk in use
// (mounted, swap, held by another device), a disk that is too small,
// read-only or not a whole disk. It works only on DISK: the partitions it
// makes, reads or shrinks are DISK's, and the boot entry it adds points at
// DISK's ESP. Beside Windows only when Windows shut down fully (not
// hibernated, not fast-started) and BitLocker is off, and only after
// ntfsresize --check; Windows keeps room to breathe. All its mounts live in a
// private mount namespace, so the desktop never sees them and they vanish
// with the helper. Tools it needs and can't find are named plainly.
//
// For tests, as root without pkexec, "--source DISK" goes first: Zirah is
// copied from that disk (an image on a loop device) instead of the running
// system, loop devices may be targets, and the firmware is left alone (no
// boot entry, no Secure Boot key). "--pretend-windows PART" after it takes
// PART for a Windows that shut down fully, half full, which can't be shrunk
// (for build machines without NTFS tools to make a real one).
// "--min-bytes BYTES" (tests, root without pkexec, before the command)
// accepts disks smaller than Zirah's 40 GB, for virtual test disks; all
// else is as in a real install (boot entry, Secure Boot key).
#include "../common/checkid.h"

#include <crypt.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/btrfs.h>
#include <linux/fs.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace
{
using u64 = std::uint64_t;
constexpr u64 MiB = 1024ull * 1024;
constexpr u64 GiB = 1024ull * MiB;
// The least room Zirah takes: both system copies and their start files
// (about 9 GiB), and room for files. The app says "Needs 40 GB".
constexpr u64 kMinBytes = 40'000'000'000ull;
// Windows keeps this much free space beyond what it uses, at the least
constexpr u64 kWindowsBreathe = 10 * GiB;
constexpr u64 kUsrBytes = 4 * GiB;          // room to grow, per the contract
constexpr u64 kVerityBytes = 64 * MiB;      // covers 4 GiB of usr and more
// Every signature partition is 16 KiB: the image's (mkosi.repart/12, the
// size systemd-repart gives them; it takes no other), the stick's slot B
// (repart.d/32) and these two, so an update's signature file (the image's
// whole partition) fits wherever it's written. (It was 1 MiB here before.)
constexpr u64 kSigBytes = 16 * 1024;
constexpr u64 kBootBytes = 1 * GiB;         // the ESP, or XBOOTLDR beside Windows
// Zirah's Secure Boot certificate (DER), for MokManager (Stage 5 puts it here)
constexpr const char *kMokKey = "/usr/share/zirah/secureboot/zirah-mok.der";
// The installed disk's mark for the initrd, beside the start files (see setUpStart)
constexpr const char *kInstalledMark = "loader/zirah/installed";
// Where Zirah kept it before (a systemd credential, which systemd-stub measures into PCR 12)
constexpr const char *kOldMark = "loader/credentials/zirah.installed.cred";
// What the stick carries to the computer, beside the mark (see writeCarry), and the
// start-up screen's keyboard (the same file zirah-settings-helper keyboard writes)
constexpr const char *kCarryFile = "loader/zirah/carry";
constexpr const char *kKeyboardFile = "loader/zirah/keyboard";

// GPT partition types (the Discoverable Partitions Specification)
constexpr const char *kEsp = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b";
constexpr const char *kXbootldr = "bc13c2ff-59e6-4262-a352-b275fd6f7172";
constexpr const char *kMsData = "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7";
constexpr const char *kMsr = "e3c9e316-0b5c-4db8-817d-f92df00215ae";
constexpr const char *kWinRe = "de94bba4-06d1-4d40-a16a-bfd50179d6ac";
constexpr const char *kLinux = "0fc63daf-8483-4772-8e79-3d69d8477de4";
constexpr const char *kSwap = "0657fd6d-a4ab-43c4-84e5-0933c84b4f4f";
// What systemd-gpt-auto-generator would mount from Zirah's disk whatever the
// architecture: /home, /srv, /var and /tmp
constexpr const char *kHome = "933ac7e1-2eb4-4f13-b844-0e14e2aef915";
constexpr const char *kSrv = "3b8f8425-20e0-4f3b-907f-1a25a76f98e8";
constexpr const char *kVar = "4d21b016-b534-45c2-a9fb-5c16e091fd2d";
constexpr const char *kTmp = "7ec6f557-3bc5-4aca-b293-16ef5df639d1";
// "Choose my own": Your files is at least this big (the app's slider starts here)
constexpr u64 kFilesMinBytes = 30'000'000'000ull;
// ... and gets its room at the first start with this much to spare (see installOwn)
constexpr u64 kFilesSlack = 16 * MiB;
// At most this many extra places at install (each a line in the mark)
constexpr size_t kMaxPlaces = 4;
// Zirah's swap part (0.9.6) is at least this big (the app's 1 GB), or there's none
constexpr u64 kSwapMinBytes = 1'000'000'000ull;
struct ArchTypes { const char *usr, *verity, *sig, *root, *efi; };
const ArchTypes kArm64{"b0e01050-ee5f-4390-949a-9101b17104e9", "6e11a4e7-fbca-4ded-b9e9-e1a512bb664e",
                       "c23ce4ff-44bd-4b00-b2d4-b41b3419e02a", "b921b045-1df0-41c3-af44-4c6f280d3fae", "aa64"};
const ArchTypes kX64{"8484680c-9521-48c6-9c11-b0720656f69e", "77ff5f63-e7b6-4633-acf4-1565b864c0e6",
                     "e7bb33fb-06cf-4e81-8273-e543b413e2e2", "4f68bce3-e8cd-4db1-96e7-fbcaf984b709", "x64"};
const ArchTypes &arch()
{
    static const ArchTypes *a = [] {
        utsname u{};
        uname(&u);
        return std::string(u.machine) == "aarch64" ? &kArm64 : &kX64;
    }();
    return *a;
}

bool g_test = false;                 // --source: a test run (see the top)
u64 g_minBytes = kMinBytes;          // --min-bytes: smaller test disks (see the top)
std::string g_testSource, g_pretendWindows;

struct Failure
{
    std::string why;
    std::string kind;    // for the app: "wrongkey", "busy", "space"
};
[[noreturn]] void fail(const std::string &why) { throw Failure{why, {}}; }
[[noreturn]] void failKind(const std::string &kind, const std::string &why) { throw Failure{why, kind}; }

// ---- JSON: a small reader (lsblk, sfdisk, the verity signature) and writing ----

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
std::string flag(bool v) { return v ? "true" : "false"; }

void emit(const std::string &line)
{
    // The window may have been closed: installing goes on (SIGPIPE is ignored)
    std::string l = line + "\n";
    ssize_t w = write(STDOUT_FILENO, l.data(), l.size());
    (void)w;
}

int g_lastPct = -1;
void progress(const char *stage, int pct, int stagePct, const std::string &message)
{
    pct = std::clamp(pct, 0, 100);
    g_lastPct = pct;
    emit(std::string("{\"stage\":") + q(stage) + ",\"pct\":" + std::to_string(pct) + ",\"stagePct\":" +
         std::to_string(std::clamp(stagePct, 0, 100)) + ",\"message\":" + q(message) + "}");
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
bool exists(const std::string &p) { struct stat st{}; return lstat(p.c_str(), &st) == 0; }
bool isDir(const std::string &p) { struct stat st{}; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
std::string baseName(const std::string &p) { const size_t s = p.rfind('/'); return s == std::string::npos ? p : p.substr(s + 1); }
std::string dirName(const std::string &p) { const size_t s = p.rfind('/'); return s == std::string::npos ? "." : p.substr(0, s); }
u64 roundUp(u64 v, u64 to) { return (v + to - 1) / to * to; }
std::string gb(u64 bytes)
{
    char b[32];
    const double g = double(bytes) / 1e9;
    if (g < 1) std::snprintf(b, sizeof b, "%.0f MB", double(bytes) / 1e6);
    else std::snprintf(b, sizeof b, g >= 100 ? "%.0f GB" : "%.1f GB", g);
    return b;
}
// Version strings: digits and dots (the contract), compared number by number
bool versionLess(const std::string &a, const std::string &b)
{
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        const unsigned long x = std::strtoul(a.c_str() + i, nullptr, 10), y = std::strtoul(b.c_str() + j, nullptr, 10);
        if (x != y) return x < y;
        i = a.find('.', i); j = b.find('.', j);
        if (i == std::string::npos || j == std::string::npos) return i == std::string::npos && j != std::string::npos;
        ++i; ++j;
    }
    return false;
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
    if (p.empty()) fail(name + " isn’t on this system. Zirah needs it for this (Debian package " + package + ").");
    return p;
}

struct Result
{
    int status = -1;
    std::string out, err;
};

// A program, without a shell, with a small fixed environment (and `env`
// added); `input` goes to its standard input; `tick` is called about three
// times a second while it runs (progress)
Result run(const std::vector<std::string> &argv, const std::string &input = {}, const std::vector<std::string> &env = {},
           const std::function<void()> &tick = {})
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
        std::vector<std::string> e{"PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LC_ALL=C.UTF-8", "SYSTEMD_PAGER=", "SYSTEMD_COLORS=0"};
        e.insert(e.end(), env.begin(), env.end());
        std::vector<char *> envp;
        for (std::string &s : e) envp.push_back(s.data());
        envp.push_back(nullptr);
        signal(SIGPIPE, SIG_DFL);
        execve(args[0], args.data(), envp.data());
        _exit(127);
    }
    close(in[0]); close(out[1]); close(err[1]);
    if (!input.empty()) { ssize_t w = write(in[1], input.data(), input.size()); (void)w; }
    close(in[1]);
    pollfd fds[2] = {{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
    int open = 2;
    char buf[8192];
    // Ticks go by the clock: a chatty program (systemd-repart's own progress) mustn't starve them
    auto lastTick = std::chrono::steady_clock::now();
    while (open > 0) {
        const int n = poll(fds, 2, 330);
        if (tick && std::chrono::steady_clock::now() - lastTick >= std::chrono::milliseconds(330)) {
            lastTick = std::chrono::steady_clock::now();
            tick();
        }
        if (n == 0) continue;
        if (n < 0) { if (errno == EINTR) continue; break; }
        for (int k = 0; k < 2; ++k) {
            if (fds[k].fd < 0 || !(fds[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const ssize_t got = read(fds[k].fd, buf, sizeof buf);
            if (got > 0) (k == 0 ? r.out : r.err).append(buf, size_t(got));
            else { close(fds[k].fd); fds[k].fd = -1; --open; }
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
    return nl == std::string::npos ? s : s.substr(nl + 1);
}
void settle()
{
    if (const std::string u = tool("udevadm"); !u.empty()) run({u, "settle", "--timeout=20"});
}

// ---- mounts: all in a private namespace ----

std::string g_work;   // /run/zirah-install.XXXXXX
std::vector<std::string> g_mounts;
void privateMounts()
{
    if (unshare(CLONE_NEWNS) != 0 || mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0)
        fail("The helper couldn’t keep its work to itself (a private mount namespace).");
    char tmpl[] = "/run/zirah-install.XXXXXX";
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
    // Already mounted read-write elsewhere (the stick's own start-up partition,
    // which systemd mounts at /boot when something looks there): the kernel
    // refuses a read-only second mount of it (EBUSY), not a second view of the
    // same mount. Nothing here writes through it.
    if (readOnly && errno == EBUSY &&
        mount(dev.c_str(), dir.c_str(), type.c_str(), flags & ~MS_RDONLY, options.empty() ? nullptr : options.c_str()) == 0) {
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
    sync();
    if (umount2(dir.c_str(), 0) != 0) umount2(dir.c_str(), MNT_DETACH);
    g_mounts.erase(std::remove(g_mounts.begin(), g_mounts.end(), dir), g_mounts.end());
}
void cleanUp()
{
    for (auto it = g_mounts.rbegin(); it != g_mounts.rend(); ++it) umount2(it->c_str(), MNT_DETACH);
    g_mounts.clear();
    if (!g_work.empty()) run({"/bin/rm", "-rf", "--one-file-system", g_work});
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

// ---- disks ----

struct Part
{
    std::string path, name;
    int number = 0;
    u64 start = 0, size = 0;       // bytes
    std::string type, label, uuid, attrs;   // GPT: type GUID, name, PARTUUID (lower case)
    std::string fs, fsLabel, fsUuid;
    long long used = -1, free = -1;   // bytes, when it was mounted to look (-1: not looked)
    std::string system;               // the system on it, from its os-release ("Ubuntu 22.04")
};
struct Disk
{
    std::string path, name, model, tran, kind, pttype;
    u64 size = 0, sector = 512, firstUsable = 0, lastUsable = 0;   // bytes
    bool removable = false, readOnly = false;
    std::vector<Part> parts;
};

std::string sysName(const std::string &devPath) { return baseName(devPath); }

// The partition table as sfdisk reads it: start, size, type, UUID and name per partition
void readTable(Disk &d)
{
    d.parts.clear();
    d.pttype.clear();
    const std::string sf = tool("sfdisk");
    if (sf.empty()) return;
    const Result r = run({sf, "--json", d.path});
    if (r.status != 0) return;
    const J t = parseJson(r.out)["partitiontable"];
    d.pttype = t["label"].str();
    d.sector = t["sectorsize"].num() ? t["sectorsize"].num() : 512;
    d.firstUsable = t["firstlba"].num() * d.sector;
    d.lastUsable = t["lastlba"].num() ? (t["lastlba"].num() + 1) * d.sector : d.size;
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
        // The partition's number: the digits at the end of its name
        size_t k = part.name.size();
        while (k > 0 && std::isdigit((unsigned char)part.name[k - 1])) --k;
        part.number = std::atoi(part.name.c_str() + k);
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
        else if (line.rfind("UUID=", 0) == 0) p.fsUuid = lower(line.substr(5));
    }
}

std::vector<Disk> listDisks()
{
    const Result r = run({need("lsblk", "util-linux"), "--json", "-b", "-O"});
    if (r.status != 0) fail("lsblk couldn’t list the disks: " + lastWords(r));
    std::vector<Disk> disks;
    const J all = parseJson(r.out);
    for (const J &b : all["blockdevices"].a) {
        Disk d;
        d.kind = b["type"].str();
        d.name = b["name"].str();
        d.path = b["path"].str().empty() ? "/dev/" + d.name : b["path"].str();
        d.size = b["size"].num();
        if (d.size == 0) continue;
        if (d.kind == "loop") { if (!g_test) continue; }
        else if (d.kind != "disk") continue;
        if (d.name.rfind("zram", 0) == 0 || d.name.find("boot") != std::string::npos || d.name.find("rpmb") != std::string::npos) continue;
        d.model = trim(b["model"].str());
        d.tran = b["tran"].str();
        d.removable = b["rm"].yes() || b["hotplug"].yes();
        d.readOnly = b["ro"].yes();
        readTable(d);
        disks.push_back(d);
    }
    return disks;
}
Disk findDisk(const std::string &path)
{
    for (const Disk &d : listDisks())
        if (d.path == path) return d;
    if (exists("/sys/class/block/" + sysName(path) + "/loop")) fail("Zirah doesn’t install onto loop devices.");
    fail(path + " isn’t a disk Zirah can use (it must be a whole disk, not a partition).");
}

// The whole disks under a block device (through partitions, device-mapper, loops)
void wholeDisks(const std::string &sysPath, std::set<std::string> &out, int depth = 0)
{
    if (depth > 8) return;
    char real[PATH_MAX];
    if (!realpath(sysPath.c_str(), real)) return;
    const std::string p = real;
    const std::string slaves = p + "/slaves";
    bool any = false;
    if (DIR *d = opendir(slaves.c_str())) {
        while (dirent *e = readdir(d)) {
            if (e->d_name[0] == '.') continue;
            any = true;
            wholeDisks("/sys/class/block/" + std::string(e->d_name), out, depth + 1);
        }
        closedir(d);
    }
    if (any) return;
    // A loop device: the disk its backing file lives on
    const std::string backing = trim(readFile(p + "/loop/backing_file", 4096));
    if (!backing.empty()) {
        struct stat st{};
        if (stat(backing.c_str(), &st) == 0 && major(st.st_dev) != 0)
            wholeDisks("/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev)), out, depth + 1);
        out.insert("/dev/" + baseName(p));
        return;
    }
    if (exists(p + "/partition")) out.insert("/dev/" + baseName(dirName(p)));
    else out.insert("/dev/" + baseName(p));
}
// The disks Zirah runs from: under /, /usr and the start-up partitions
std::set<std::string> bootDisks()
{
    std::set<std::string> out;
    for (const char *mp : {"/", "/usr", "/boot", "/efi", "/var", "/home", "/run/initramfs/live"}) {
        struct stat st{};
        if (stat(mp, &st) != 0 || major(st.st_dev) == 0) continue;
        wholeDisks("/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev)), out);
    }
    // And whatever holds swap
    const std::string swaps = readFile("/proc/swaps", 1 << 16);
    size_t pos = swaps.find('\n');
    while (pos != std::string::npos && pos + 1 < swaps.size()) {
        const size_t nl = swaps.find('\n', pos + 1);
        const std::string line = swaps.substr(pos + 1, nl == std::string::npos ? std::string::npos : nl - pos - 1);
        pos = nl;
        const std::string dev = line.substr(0, line.find_first_of(" \t"));
        struct stat st{};
        if (dev.rfind("/dev/", 0) == 0 && stat(dev.c_str(), &st) == 0 && S_ISBLK(st.st_mode))
            wholeDisks("/sys/dev/block/" + std::to_string(major(st.st_rdev)) + ":" + std::to_string(minor(st.st_rdev)), out);
    }
    if (g_test) out.insert(g_testSource);
    return out;
}
// Nothing on the disk is in use: an exclusive open fails while any of its
// partitions is mounted, swapped on or held by another device
bool inUse(const std::string &disk)
{
    const int fd = open(disk.c_str(), O_RDONLY | O_EXCL | O_CLOEXEC);
    if (fd < 0) return errno == EBUSY;
    close(fd);
    return false;
}

// Unallocated space: the gaps between partitions, 1 MiB or more
struct Gap { u64 start, size; };
std::vector<Gap> gaps(const Disk &d)
{
    std::vector<Gap> out;
    if (d.pttype.empty()) { out.push_back({0, d.size}); return out; }
    u64 at = d.firstUsable;
    for (const Part &p : d.parts) {
        if (p.start > at && p.start - at >= MiB) out.push_back({at, p.start - at});
        at = std::max(at, p.start + p.size);
    }
    if (d.lastUsable > at && d.lastUsable - at >= MiB) out.push_back({at, d.lastUsable - at});
    return out;
}
u64 gapAfter(const Disk &d, const Part &p)
{
    const u64 end = p.start + p.size;
    u64 next = d.lastUsable;
    for (const Part &o : d.parts)
        if (o.start >= end) { next = std::min(next, o.start); }
    return next > end ? next - end : 0;
}

// ---- Windows ----

struct Windows
{
    bool found = false, bitlocker = false, hibernated = false, fastStartup = false, readable = false;
    std::string version, partition, esp;
    u64 size = 0, used = 0, minKeep = 0, gap = 0;
    u64 espSize = 0, espFree = 0;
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

u64 ntfsMinimum(const std::string &dev, std::string *why)
{
    const std::string nr = tool("ntfsresize");
    if (nr.empty()) return 0;
    const Result r = run({nr, "--info", "--no-progress-bar", dev});
    std::smatch m;
    static const std::regex might("You might resize at ([0-9]+) bytes");
    const std::string all = r.out + r.err;
    if (std::regex_search(all, m, might)) return std::strtoull(m[1].str().c_str(), nullptr, 10);
    if (why) *why = lastWords(r);
    return 0;
}

Windows inspectWindows(Disk &d)
{
    Windows w;
    w.ntfsTools = !tool("ntfsresize").empty();
    // Windows' start files on an ESP of this disk
    for (Part &p : d.parts) {
        if (p.type != kEsp) continue;
        if (p.fs.empty()) probe(p);
        const std::string dir = newDir("esp-" + p.name);
        if (!mountFs(p.path, dir, "vfat", true)) continue;
        struct statvfs sv{};
        if (statvfs(dir.c_str(), &sv) == 0) {
            p.used = (long long)((sv.f_blocks - sv.f_bfree) * sv.f_frsize);
            p.free = (long long)(u64(sv.f_bavail) * sv.f_frsize);
            if (w.esp.empty() || !findPathCi(dir, {"EFI", "Microsoft", "Boot", "bootmgfw.efi"}).empty()) {
                w.espSize = p.size;
                w.espFree = u64(sv.f_bavail) * sv.f_frsize;
            }
        }
        if (!findPathCi(dir, {"EFI", "Microsoft", "Boot", "bootmgfw.efi"}).empty()) { w.found = true; w.esp = p.path; }
        unmount(dir);
    }
    for (Part &p : d.parts) {
        if (p.fs.empty()) probe(p);
        if (g_test && p.path == g_pretendWindows) {
            w.found = w.readable = true;
            w.partition = p.path;
            w.size = p.size;
            w.used = p.size / 2;
            w.version = "Windows 11";
            w.ntfsTools = false;
            continue;
        }
        if (p.fs == "BitLocker") {
            // A locked Windows partition: its contents can't be read, but it's Windows
            w.found = w.found || p.type == kMsData;
            w.bitlocker = true;
            if (w.partition.empty() || p.size > w.size) { w.partition = p.path; w.size = p.size; }
            continue;
        }
        if (p.fs != "ntfs") continue;
        const std::string dir = newDir("ntfs-" + p.name);
        if (!mountNtfs(p.path, dir)) continue;
        struct statvfs sv{};
        if (statvfs(dir.c_str(), &sv) == 0) p.used = (long long)((sv.f_blocks - sv.f_bfree) * sv.f_frsize);
        const std::string system32 = findPathCi(dir, {"Windows", "System32"});
        if (!system32.empty() && isDir(system32)) {
            w.found = true;
            w.readable = true;
            w.partition = p.path;
            w.size = p.size;
            w.used = p.used > 0 ? u64(p.used) : 0;
            w.version = windowsVersion(system32);
            // A sleeping session in hiberfil.sys ("hibr"/"HIBR"): hibernated, or
            // shut down with Fast Startup (Windows 8 and later's default)
            const std::string hib = findCi(dir, "hiberfil.sys");
            if (!hib.empty()) {
                const std::string head = lower(readFile(hib, 4));
                if (head == "hibr") {
                    w.hibernated = true;
                    w.fastStartup = w.version != "Windows 7" && w.version != "Windows";
                }
            }
        }
        unmount(dir);
    }
    if (w.found && !w.partition.empty()) {
        for (const Part &p : d.parts)
            if (p.path == w.partition) {
                w.gap = gapAfter(d, p);
                break;
            }
        if (!w.bitlocker && !w.hibernated && w.readable) {
            // What Windows must keep: ntfsresize's smallest size (or what it
            // uses) and room to breathe
            std::string why;
            const u64 smallest = std::max(ntfsMinimum(w.partition, &why), w.used);
            w.minKeep = std::min(w.size, roundUp(smallest + std::max(kWindowsBreathe, smallest / 10), MiB));
        } else {
            w.minKeep = w.size;
        }
    }
    return w;
}

// ---- Zirah on a disk ----

struct Slot { Part usr, verity, sig; bool empty = true; std::string version; };
struct ZirahOnDisk
{
    std::vector<Slot> slots;
    Part data;
    bool hasData = false, encrypted = false;
    std::vector<std::string> versions;
    struct Kernel { std::string version; int left = -1, done = -1; };
    std::vector<Kernel> kernels;
};
// The three partitions of each copy, in order on the disk
ZirahOnDisk findZirah(const Disk &d)
{
    ZirahOnDisk f;
    const ArchTypes &a = arch();
    for (const Part &p : d.parts) {
        if (p.type == a.usr) {
            Slot s;
            s.usr = p;
            s.empty = p.label == "_empty" || p.label.rfind("zirah_", 0) != 0;
            if (!s.empty) s.version = p.label.substr(sizeof("zirah_") - 1);
            f.slots.push_back(s);
        } else if (p.type == a.verity && !f.slots.empty()) f.slots.back().verity = p;
        else if (p.type == a.sig && !f.slots.empty()) f.slots.back().sig = p;
        else if (p.type == a.root && p.label == "zirah-data") { f.data = p; f.hasData = true; }
    }
    for (const Slot &s : f.slots)
        if (!s.empty) f.versions.push_back(s.version);
    return f;
}
// Its start files, with their boot counters (zirah_1.5+0-3.efi: no tries left, 3 failed)
void readKernels(Disk &d, ZirahOnDisk &f)
{
    for (Part &p : d.parts) {
        if (p.type != kEsp && p.type != kXbootldr) continue;
        const std::string dir = newDir("k-" + p.name);
        if (!mountFs(p.path, dir, "vfat", true)) continue;
        const std::string linuxDir = findPathCi(dir, {"EFI", "Linux"});
        if (DIR *dd = linuxDir.empty() ? nullptr : opendir(linuxDir.c_str())) {
            static const std::regex name("^zirah_([0-9.]+)(\\+([0-9]+)(-([0-9]+))?)?\\.efi$", std::regex::icase);
            while (dirent *e = readdir(dd)) {
                std::cmatch m;
                if (!std::regex_match(e->d_name, m, name)) continue;
                ZirahOnDisk::Kernel k;
                k.version = m[1].str();
                if (m[3].matched) k.left = std::atoi(m[3].str().c_str());
                if (m[5].matched) k.done = std::atoi(m[5].str().c_str());
                f.kernels.push_back(k);
            }
            closedir(dd);
        }
        unmount(dir);
    }
}

// ---- the stick: what gets copied ----

struct Source
{
    std::string disk, version, uki;    // uki: a copy of its start file in the work folder
    Part usr, verity, sig, esp;
    std::string rootHash;
    u64 ukiBytes = 0;
};

std::string uuidHex(const std::string &uuid)
{
    std::string h;
    for (char c : uuid) if (c != '-') h += char(std::tolower((unsigned char)c));
    return h;
}
// The verity signature partition holds JSON: {"rootHash": "…", "signature": "…"}
std::string sigRootHash(const Part &sig)
{
    const std::string data = readFile(sig.path, 64 * 1024);
    const std::string text = data.substr(0, data.find('\0'));
    return lower(parseJson(text)["rootHash"].str());
}

Source findSource()
{
    Source s;
    const ArchTypes &a = arch();
    Disk disk;
    if (g_test) {
        disk.path = g_testSource;
        disk.name = sysName(g_testSource);
        readTable(disk);
        // The newest Zirah on that disk
        for (const Part &p : disk.parts)
            if (p.type == a.usr && p.label.rfind("zirah_", 0) == 0 && (s.usr.path.empty() || versionLess(s.usr.label.substr(sizeof("zirah_") - 1), p.label.substr(sizeof("zirah_") - 1))))
                s.usr = p;
    } else {
        // /usr as the stick runs it: dm-verity over its usr and verity partitions
        struct stat st{};
        if (stat("/usr", &st) != 0) fail("The helper couldn’t look at the running system.");
        const std::string dm = "/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev));
        const std::string dmUuid = trim(readFile(dm + "/dm/uuid", 4096));
        if (major(st.st_dev) == 0 || dmUuid.rfind("CRYPT-VERITY-", 0) != 0)
            fail("This Zirah isn’t running from an install stick: its system isn’t the sealed, verified kind that can be copied to a disk.");
        std::set<std::string> under;
        wholeDisks(dm, under);
        if (under.size() != 1) fail("The stick’s system is spread over more than one disk; the helper can’t tell what to copy.");
        disk.path = *under.begin();
        disk.name = sysName(disk.path);
        readTable(disk);
        // The partitions under /usr's verity device
        std::set<std::string> slaves;
        if (DIR *d = opendir((dm + "/slaves").c_str())) {
            while (dirent *e = readdir(d)) if (e->d_name[0] != '.') slaves.insert(e->d_name);
            closedir(d);
        }
        for (const Part &p : disk.parts)
            if (p.type == a.usr && slaves.count(p.name)) s.usr = p;
    }
    if (s.usr.path.empty()) fail("Zirah’s system wasn’t found on " + disk.path + ".");
    s.disk = disk.path;
    s.version = s.usr.label.substr(sizeof("zirah_") - 1);
    for (const Part &p : disk.parts) {
        if (p.type == a.verity && p.label == s.usr.label + "_verity") s.verity = p;
        else if (p.type == a.sig && p.label == s.usr.label + "_verity_sig") s.sig = p;
        else if (p.type == kEsp && s.esp.path.empty()) s.esp = p;
    }
    if (s.verity.path.empty()) fail("The stick’s system has no verity partition (" + s.usr.label + "_verity); it can’t be checked, so it isn’t copied.");
    if (s.sig.path.empty()) fail("The stick’s system has no signature partition (" + s.usr.label + "_verity_sig).");
    if (s.esp.path.empty()) fail("The stick has no start-up partition (ESP).");
    s.rootHash = sigRootHash(s.sig);
    const std::string fromUuids = uuidHex(s.usr.uuid) + uuidHex(s.verity.uuid);
    if (s.rootHash.empty()) s.rootHash = fromUuids;
    // Its start file (UKI): EFI/Linux/zirah_<version>.efi, maybe with a boot
    // counter, on the ESP or, on a stick made from the .iso that has updated
    // itself, on the stick's own start-up partition (XBOOTLDR "zirah-boot")
    const std::regex name("^zirah_" + std::regex_replace(s.version, std::regex("\\."), "\\.") + "(\\+[0-9]+(-[0-9]+)?)?\\.efi$", std::regex::icase);
    std::vector<const Part *> homes{&s.esp};
    for (const Part &p : disk.parts)
        if (p.type == kXbootldr) homes.push_back(&p);
    bool readAny = false;
    for (const Part *home : homes) {
        const std::string dir = newDir("source-boot");
        if (!mountFs(home->path, dir, "vfat", true)) continue;
        readAny = true;
        const std::string linuxDir = findPathCi(dir, {"EFI", "Linux"});
        std::string best;
        if (DIR *d = linuxDir.empty() ? nullptr : opendir(linuxDir.c_str())) {
            while (dirent *e = readdir(d))
                if (std::regex_match(e->d_name, name) && (best.empty() || std::strlen(e->d_name) < best.size())) best = e->d_name;
            closedir(d);
        }
        if (best.empty()) { unmount(dir); continue; }
        s.uki = g_work + "/zirah_" + s.version + ".efi";
        const Result cp = run({"/bin/cp", "--", linuxDir + "/" + best, s.uki});
        unmount(dir);
        if (cp.status != 0) fail("The stick’s start file couldn’t be read: " + lastWords(cp));
        break;
    }
    if (!readAny) fail("The stick’s start-up partition couldn’t be read.");
    if (s.uki.empty()) fail("The stick has no start file for Zirah " + s.version + " (EFI/Linux/zirah_" + s.version + ".efi).");
    struct stat st{};
    stat(s.uki.c_str(), &st);
    s.ukiBytes = u64(st.st_size);
    return s;
}

// ---- writing ----

// The disk's byte counters (sectors read and written), for progress
std::pair<u64, u64> ioCounters(const std::string &disk)
{
    const std::string s = readFile("/sys/class/block/" + sysName(disk) + "/stat", 4096);
    unsigned long long f[11] = {};
    std::sscanf(s.c_str(), "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6],
                &f[7], &f[8], &f[9], &f[10]);
    return {f[2] * 512, f[6] * 512};
}

bool writeText(const std::string &path, const std::string &text)
{
    const std::string tmp = path + ".new";
    FILE *f = std::fopen(tmp.c_str(), "we");
    if (!f) return false;
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = std::fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    std::fclose(f);
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

// ---- carried to the computer ----------------------------------------------------------------
//
// What was picked on the stick (Welcome's language step, or Try Zirah) goes
// in a small data file beside the install mark, /loader/zirah/carry, which
// the installed computer's initrd copies into /run/zirah-start (as it does
// the mark and the keyboard: zirah-start-files) and a root service before
// the login screen applies, then wipes (zirah-carried, src/welcome/system).
// Like the mark it is plain data the initrd reads, never a systemd
// credential, so it stays out of PCR 12; and nothing signs it, so the reader
// checks every value as strictly as this writer does. At most 512 bytes:
//   language=de_DE  keyboard=de  variant=nodeadkeys  timezone=Europe/Berlin
//   wifi-ssid=HEX   (the network's name, hex: any bytes, 1 to 32)
//   wifi-passphrase=HEX (8 to 63 printable ASCII) | wifi-key=64 hex digits | wifi-open=yes
// The Wi-Fi password sits on the FAT start-up partition in the clear until
// the computer's first start removes it (zeros written over it first).
std::string g_carry;           // the file, checked, or "" (nothing carried)
std::string g_carryKeyboard;   // /loader/zirah/keyboard, or "" (US, or nothing carried)
std::string g_carriedWifi;     // the network's name, when it goes too
std::vector<std::string> g_carried;   // what goes: language, keyboard, timezone, wifi

std::string hexOf(const std::string &s)
{
    static const char *d = "0123456789abcdef";
    std::string out;
    for (unsigned char c : s) { out += d[c >> 4]; out += d[c & 15]; }
    return out;
}

bool carryLocale(const std::string &l)
{
    if (!std::regex_match(l, std::regex("^[a-z]{2,3}_[A-Z]{2}$"))) return false;
    for (const char *f : {"/usr/share/i18n/SUPPORTED", "/usr/share/zirah/SUPPORTED"})
        if (("\n" + readFile(f, 1 << 20)).find("\n" + l + ".UTF-8 UTF-8") != std::string::npos) return true;
    return false;
}

bool carryKeyboard(const std::string &layout, const std::string &variant)
{
    if (!std::regex_match(layout, std::regex("^[a-z]{2,8}$"))) return false;
    if (!variant.empty() && !std::regex_match(variant, std::regex("^[A-Za-z0-9_-]{1,32}$"))) return false;
    const std::string symbols = readFile("/usr/share/X11/xkb/symbols/" + layout, 4 << 20);
    if (symbols.empty()) return false;
    return variant.empty() || symbols.find("xkb_symbols \"" + variant + "\"") != std::string::npos;
}

bool carryZone(const std::string &z)
{
    if (!std::regex_match(z, std::regex("^[A-Za-z0-9_+-]+(/[A-Za-z0-9_+-]+){0,2}$"))) return false;
    char *real = realpath(("/usr/share/zoneinfo/" + z).c_str(), nullptr);
    if (!real) return false;
    const std::string r = real;
    std::free(real);
    struct stat st{};
    return r.rfind("/usr/share/zoneinfo/", 0) == 0 && stat(r.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// A network the stick knows (iwd's file for it), as carry lines: "" when it
// isn't known, or is one this can't carry (802.1X, a hidden password)
std::string carryWifi(const std::string &ssid)
{
    if (ssid.empty() || ssid.size() > 32 || ssid.find('\0') != std::string::npos) return {};
    // iwd's file names: the name itself when it's only letters, digits, space, _ and -; else "=" and hex
    bool plain = true;
    for (unsigned char c : ssid) if (!std::isalnum(c) && c != ' ' && c != '_' && c != '-') plain = false;
    const std::string base = "/var/lib/iwd/" + (plain ? ssid : "=" + hexOf(ssid));
    struct stat st{};
    if (lstat((base + ".open").c_str(), &st) == 0 && S_ISREG(st.st_mode)) return "wifi-ssid=" + hexOf(ssid) + "\nwifi-open=yes\n";
    if (lstat((base + ".psk").c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return {};
    const std::string ini = readFile(base + ".psk", 16384);
    auto value = [&ini](const std::string &key) {
        size_t at = 0;
        while ((at = ini.find(key + "=", at)) != std::string::npos) {
            if (at == 0 || ini[at - 1] == '\n') {
                const size_t end = ini.find('\n', at);
                return ini.substr(at + key.size() + 1, end == std::string::npos ? std::string::npos : end - at - key.size() - 1);
            }
            at += key.size();
        }
        return std::string();
    };
    const std::string pass = value("Passphrase"), key = value("PreSharedKey");
    if (pass.size() >= 8 && pass.size() <= 63 && std::all_of(pass.begin(), pass.end(), [](unsigned char c) { return c >= 0x20 && c < 0x7f; }))
        return "wifi-ssid=" + hexOf(ssid) + "\nwifi-passphrase=" + hexOf(pass) + "\n";
    if (std::regex_match(key, std::regex("^[0-9a-fA-F]{64}$"))) return "wifi-ssid=" + hexOf(ssid) + "\nwifi-key=" + key + "\n";
    return {};
}

// Standard input's "key=value" lines, in order (install's carry, and its own parts)
std::vector<std::pair<std::string, std::string>> g_input;
void readInput()
{
    std::string in;
    char buf[1024];
    ssize_t n;
    while (in.size() < 16384 && (n = read(STDIN_FILENO, buf, sizeof buf)) > 0) in.append(buf, size_t(n));
    size_t pos = 0;
    while (pos < in.size()) {
        size_t nl = in.find('\n', pos);
        if (nl == std::string::npos) nl = in.size();
        const std::string line = in.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t eq = line.find('=');
        if (eq != std::string::npos) g_input.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
    std::fill(in.begin(), in.end(), '\0');
}

// Standard input's choices, checked, into g_carry (install's "carry")
void readCarry()
{
    std::map<std::string, std::string> v;
    for (const auto &[key, value] : g_input)
        if (key == "language" || key == "keyboard" || key == "variant" || key == "timezone" || key == "wifi") v[key] = value;
    std::string out;
    if (carryLocale(v["language"])) { out += "language=" + v["language"] + "\n"; g_carried.push_back("language"); }
    if (carryKeyboard(v["keyboard"], v["variant"])) {
        out += "keyboard=" + v["keyboard"] + "\n";
        if (!v["variant"].empty()) out += "variant=" + v["variant"] + "\n";
        if (v["keyboard"] != "us" || !v["variant"].empty()) g_carryKeyboard = "layout=" + v["keyboard"] + "\nvariant=" + v["variant"] + "\n";
        g_carried.push_back("keyboard");
    }
    if (carryZone(v["timezone"])) { out += "timezone=" + v["timezone"] + "\n"; g_carried.push_back("timezone"); }
    const std::string wifi = carryWifi(v["wifi"]);
    if (!wifi.empty() && out.size() + wifi.size() <= 512) { out += wifi; g_carriedWifi = v["wifi"]; g_carried.push_back("wifi"); }
    if (out.size() <= 512) g_carry = out;
}

// The carried file and the start-up screen's keyboard, beside the mark in DIR/loader/zirah
void writeCarry(const std::string &dir)
{
    if (g_carry.empty()) return;
    if (!writeText(dir + "/" + kCarryFile, g_carry)) { g_carried.clear(); g_carriedWifi.clear(); }
    if (!g_carryKeyboard.empty()) writeText(dir + "/" + kKeyboardFile, g_carryKeyboard);
    std::fill(g_carry.begin(), g_carry.end(), '\0');
}

// ---- the check of this computer, carried too ----------------------------------------------------
//
// Zirah Doctor's "Will Zirah work on this computer?" keeps its report on the
// stick, one per computer (/var/lib/zirah/checks/<id>.json, written by
// zirah-doctor-helper check-keep), and notes an add-on tried from the stick
// (<id>.addons: NVIDIA's). An install from the stick takes the report of the
// computer it installs on, and that add-on's image for this version, beside
// the mark: /loader/zirah/check.json and /loader/zirah/addons/NAME_<version>.raw.
// The initrd notes them (zirah-start-files) and, at the first start, before
// the add-ons are linked, zirah-welcome-helper carried-check moves them into
// /var/lib/zirah: Doctor › This computer shows the report, and the add-on
// comes in at that very start (zirah-addons-link checks its signatures, as
// for any add-on). An add-on with no room on the partition is left: Control
// Panel › Drivers offers it once the computer is online.
const char *kChecks = "/var/lib/zirah/checks";
std::string g_checkReport;              // the report, checked, or ""
std::vector<std::string> g_checkAddons; // add-ons tried with it

bool onInstallStick()
{
    struct stat st{};
    return lstat("/run/zirah/install-stick", &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0;
}

// The kept report of this computer, as the Doctor helper wrote it (root's own file)
std::string keptCheck(std::vector<std::string> *addons = nullptr)
{
    if (!onInstallStick()) return {};
    const std::string id = zirah::checkid::thisComputer();
    const std::string file = std::string(kChecks) + "/" + id + ".json";
    struct stat st{};
    if (lstat(file.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0 || st.st_size > off_t(zirah::checkid::kReportMost)) return {};
    std::string r = readFile(file, zirah::checkid::kReportMost + 1);
    if (!zirah::checkid::reportOk(r, id)) return {};
    if (addons) {
        const std::string list = readFile(std::string(kChecks) + "/" + id + ".addons", 4096);
        size_t pos = 0;
        while (pos < list.size()) {
            size_t nl = list.find('\n', pos);
            if (nl == std::string::npos) nl = list.size();
            const std::string name = trim(list.substr(pos, nl - pos));
            pos = nl + 1;
            if (zirah::checkid::addonName(name) && std::find(addons->begin(), addons->end(), name) == addons->end()) addons->push_back(name);
        }
    }
    return r;
}

void prepareCheck() { g_checkReport = keptCheck(&g_checkAddons); }

// Beside the mark in DIR/loader/zirah: the report, and each add-on there's room for
void writeCheck(const std::string &dir, const std::string &version)
{
    if (g_checkReport.empty()) return;
    if (writeText(dir + "/loader/zirah/check.json", g_checkReport)) g_carried.push_back("check");
    for (const std::string &name : g_checkAddons) {
        const std::string file = name + "_" + version + ".raw";
        const std::string img = "/var/lib/zirah/addons/" + name + "/" + file;
        struct stat st{};
        if (lstat(img.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || version.empty()) continue;
        // Room for it and, later, an update's start file beside the two there are
        struct statvfs sv{};
        const u64 free = statvfs(dir.c_str(), &sv) == 0 ? u64(sv.f_bavail) * sv.f_frsize : 0;
        if (free < u64(st.st_size) + 160 * MiB) { g_carried.push_back("addon-later:" + name); continue; }
        run({"/bin/mkdir", "-p", dir + "/loader/zirah/addons"});
        const std::string to = dir + "/loader/zirah/addons/" + file;
        if (run({"/bin/cp", "--", img, to + ".new"}).status == 0 && run({"/bin/sync", "-f", to + ".new"}).status == 0
            && rename((to + ".new").c_str(), to.c_str()) == 0)
            g_carried.push_back("addon:" + name);
        else {
            unlink((to + ".new").c_str());
            g_carried.push_back("addon-later:" + name);
        }
    }
}

std::string carriedJson()
{
    if (g_carried.empty()) return {};
    std::string out = ",\"carried\":[";
    for (size_t i = 0; i < g_carried.size(); ++i) out += std::string(i ? "," : "") + "\"" + g_carried[i] + "\"";
    out += "]";
    if (!g_carriedWifi.empty()) out += ",\"wifi\":" + q(g_carriedWifi);
    return out;
}

// Byte for byte, with progress (Repair writes a copy into an existing slot)
void copyBlocks(const std::string &from, const std::string &to, u64 bytes, const std::function<void(u64)> &done)
{
    const int in = open(from.c_str(), O_RDONLY | O_CLOEXEC);
    int out = open(to.c_str(), O_WRONLY | O_EXCL | O_CLOEXEC);
    // udev may still be looking at a partition whose name just changed
    for (int i = 0; out < 0 && (errno == EBUSY || errno == ENOENT) && i < 10; ++i) {
        usleep(500 * 1000);
        out = open(to.c_str(), O_WRONLY | O_EXCL | O_CLOEXEC);
    }
    if (in < 0 || out < 0) {
        if (in >= 0) close(in);
        if (out >= 0) close(out);
        fail("Couldn’t open " + (in < 0 ? from : to) + " to copy Zirah (" + std::strerror(errno) + ").");
    }
    std::vector<char> buf(4 * MiB);
    u64 at = 0;
    while (at < bytes) {
        const size_t want = size_t(std::min<u64>(buf.size(), bytes - at));
        const ssize_t got = pread(in, buf.data(), want, off_t(at));
        if (got <= 0) { close(in); close(out); fail("Reading the stick failed at " + std::to_string(at / MiB) + " MiB."); }
        size_t put = 0;
        while (put < size_t(got)) {
            const ssize_t w = pwrite(out, buf.data() + put, size_t(got) - put, off_t(at + put));
            if (w <= 0) { close(in); close(out); fail("Writing " + to + " failed at " + std::to_string((at + put) / MiB) + " MiB."); }
            put += size_t(w);
        }
        at += u64(got);
        done(at);
    }
    const bool synced = fdatasync(out) == 0;
    close(in);
    close(out);
    if (!synced) fail("The copy on " + to + " couldn’t be written out.");
}

bool sameBytes(const std::string &a, const std::string &b, u64 bytes)
{
    const int x = open(a.c_str(), O_RDONLY | O_CLOEXEC), y = open(b.c_str(), O_RDONLY | O_CLOEXEC);
    bool same = x >= 0 && y >= 0;
    std::vector<char> p(MiB), r(MiB);
    for (u64 at = 0; same && at < bytes;) {
        const size_t want = size_t(std::min<u64>(MiB, bytes - at));
        same = pread(x, p.data(), want, off_t(at)) == ssize_t(want) && pread(y, r.data(), want, off_t(at)) == ssize_t(want) &&
               std::memcmp(p.data(), r.data(), want) == 0;
        at += want;
    }
    if (x >= 0) close(x);
    if (y >= 0) close(y);
    return same;
}

// "Checking the copies": the copied system against the stick's signed root
// hash (veritysetup reads every block); without veritysetup, against the stick
void checkCopy(const Source &src, const Part &usr, const Part &verity, const Part &sig, const std::string &disk, int from, int to)
{
    if (!sameBytes(src.sig.path, sig.path, src.sig.size)) fail("The copied signature isn’t the stick’s. Nothing on the disk will start it; try again.");
    const std::string vs = tool("veritysetup");
    const u64 total = src.usr.size + src.verity.size;
    const u64 base = ioCounters(disk).first;
    auto tick = [&] {
        const u64 got = ioCounters(disk).first - base;
        const int sp = total ? int(std::min<u64>(99, got * 100 / total)) : 50;
        progress("check", from + (to - from) * sp / 100, sp, "Checking the copy against Zirah’s signature");
    };
    if (!vs.empty() && src.rootHash.size() == 64) {
        progress("check", from, 0, "Checking the copy against Zirah’s signature");
        const Result r = run({vs, "verify", usr.path, verity.path, src.rootHash}, {}, {}, tick);
        if (r.status != 0) fail("The copy on the disk doesn’t match Zirah’s signature (" + lastWords(r) + "). The disk may be failing; nothing was set up to start from it.");
    } else {
        progress("check", from, 0, "Comparing the copy with the stick");
        if (!sameBytes(src.usr.path, usr.path, src.usr.size) || !sameBytes(src.verity.path, verity.path, src.verity.size))
            fail("The copy on the disk isn’t the same as the stick’s. The disk may be failing; nothing was set up to start from it.");
    }
    progress("check", to, 100, "Both checked");
}

bool secureBootOn()
{
    const std::string v = readFile("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", 64);
    return v.size() >= 5 && v[4] == 1;
}
// The firmware can do Secure Boot, on or off now: it has the SecureBoot
// variable (firmware without Secure Boot has none)
bool secureBootCapable()
{
    return readFile("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", 64).size() >= 5;
}
// What setUpStart did about Zirah's key, for the app's Done page:
// "queued" (the blue screen asks at the next start), "enrolled" (already
// trusted here: no question), "none" (no Secure Boot on this computer, or a
// test run), "nokey" (the stick has no certificate)
std::string g_mok = "none";

// The start-up chain Secure Boot needs (docs/design.md, "Start-up chain"):
// Debian's shim (signed by Microsoft's UEFI CA), its MokManager and Debian's
// systemd-boot (both signed by Debian, which shim trusts), from this system's
// /usr: the stick's, which is the version being installed.
struct ChainFile
{
    std::string from, name;
};
std::vector<ChainFile> chainFiles()
{
    const std::string e = arch().efi;
    return {{"/usr/lib/shim/shim" + e + ".efi.signed", "shim" + e + ".efi"},
            {"/usr/lib/shim/mm" + e + ".efi.signed", "mm" + e + ".efi"},
            // shim starts its second stage by Debian's grub name
            {"/usr/lib/systemd/boot/efi/systemd-boot" + e + ".efi.signed", "grub" + e + ".efi"}};
}

// A file on the start-up partition, written whole under a new name first
void putFile(const std::string &from, const std::string &to)
{
    const Result cp = run({"/bin/cp", "--", from, to + ".new"});
    if (cp.status != 0 || rename((to + ".new").c_str(), to.c_str()) != 0) {
        unlink((to + ".new").c_str());
        fail("A start-up file couldn’t be written to the start-up partition (" + lastWords(cp) + "). Is it full?");
    }
}

// The chain in DIR: shim, MokManager, systemd-boot (as grub<arch>.efi), and
// shim under SHIMNAME (BOOT<ARCH>.EFI in \EFI\BOOT, the firmware's fallback)
void putChain(const std::string &dir, const std::string &shimName)
{
    run({"/bin/mkdir", "-p", dir});
    for (const ChainFile &f : chainFiles()) {
        if (!exists(f.from)) fail(f.from + " isn’t on this system, so Zirah’s start-up chain can’t be set up (Debian packages shim-signed and systemd-boot-efi-" + std::string(arch().efi == std::string("aa64") ? "arm64" : "amd64") + "-signed).");
        putFile(f.from, dir + "/" + (f.name.rfind("shim", 0) == 0 ? shimName : f.name));
    }
}

// MokManager asks for the one-time code as a password. mokutil takes it as a
// password hash (crypt's SHA-512, the kind mokutil --generate-hash makes), so
// the code never goes through a terminal or a command line.
std::string mokPasswordHash(const std::string &code)
{
    char salt[CRYPT_GENSALT_OUTPUT_SIZE];
    if (!crypt_gensalt_rn("$6$", 0, nullptr, 0, salt, sizeof salt)) fail("The one-time code couldn’t be prepared (no salt).");
    crypt_data data{};
    const char *h = crypt_rn(code.c_str(), salt, &data, sizeof data);
    if (!h || h[0] != '$') fail("The one-time code couldn’t be prepared.");
    return h;
}

// Zirah's certificate trusted already: in the firmware's own db, or in
// MokManager's list as shim hands it to Linux (MokListRT, or the MOK table
// under /sys/firmware/efi/mok-variables when the list is long). The same
// check as Security Center's Secure Boot tile.
bool keyTrusted()
{
    const std::string der = readFile(kMokKey, 1 << 16);
    if (der.size() < 64) return false;
    std::vector<std::string> lists{"/sys/firmware/efi/mok-variables/MokListRT",
                                   "/sys/firmware/efi/efivars/db-d719b2cb-3d3a-4596-a3bc-dad00e67656f"};
    for (const char *n : {"", "1", "2", "3"})
        lists.push_back(std::string("/sys/firmware/efi/efivars/MokListRT") + n + "-605dab50-e046-4300-abb6-3dd810dd8b23");
    for (const std::string &l : lists)
        if (readFile(l, 4 << 20).find(der) != std::string::npos) return true;
    return false;
}

// Zirah's key, queued for MokManager (the blue screen at the next start)
// with the one-time code; not when the firmware or shim trusts it already
void queueMokKey(const std::string &code)
{
    if (keyTrusted()) { g_mok = "enrolled"; return; }
    const std::string mok = need("mokutil", "mokutil");
    const Result t = run({mok, "--test-key", kMokKey});
    if ((t.out + t.err).find("already enrolled") != std::string::npos) { g_mok = "enrolled"; return; }
    const std::string hashFile = g_work + "/mok-password";
    if (!writeText(hashFile, mokPasswordHash(code) + "\n")) fail("The one-time code couldn’t be written down for mokutil.");
    const Result r = run({mok, "--import", kMokKey, "--hash-file", hashFile});
    unlink(hashFile.c_str());
    if (r.status != 0) fail("Zirah’s key couldn’t be queued for the next start: " + lastWords(r));
    g_mok = "queued";
}

// What "Choose my own" adds to the start-up
struct StartExtras
{
    std::string mark;                              // more lines for the mark (Your files' kind and size, places)
    bool windowsGone = false;                      // Windows was removed: its start files leave the start-up partition that stays
    std::map<std::string, std::string> others;     // other Linux systems that stay: file system UUID → name (menu entries)
};

// Another Linux's loader on the start-up partition (EFI/<its folder>), for
// the menu: only when its grub.cfg looks for a partition that stays. "" or
// the menu entry's text.
std::string otherEntry(const std::string &folder, const std::map<std::string, std::string> &others, std::string &loader)
{
    const std::string efi = arch().efi;
    for (const std::string &name : {"shim" + efi + ".efi", "grub" + efi + ".efi"}) {
        loader = findCi(folder, name);
        if (!loader.empty()) break;
    }
    if (loader.empty()) return {};
    const std::string cfg = lower(readFile(findCi(folder, "grub.cfg"), 65536));
    for (const auto &[uuid, title] : others) {
        if (uuid.empty() || cfg.find(uuid) == std::string::npos) continue;
        if (!title.empty()) return title;
        std::string name = baseName(folder);   // "ubuntu" → "Ubuntu"
        name[0] = char(std::toupper((unsigned char)name[0]));
        return name;
    }
    return {};
}

// The start-up: Zirah's start file, systemd-boot, the menu's settings, the
// firmware's boot entry, and Zirah's key queued for MokManager
void setUpStart(const Disk &disk, const Source &src, const Part &esp, const Part *xbootldr, bool besideWindows, const std::string &code,
                int from, int to, const StartExtras &extra = {})
{
    progress("bootsetup", from, 0, "Setting up start-up");
    const std::string espDir = newDir("esp");
    if (!mountFs(esp.path, espDir, "vfat", false)) fail("Couldn’t open the start-up partition " + esp.path + ".");
    std::string bootDir;
    if (xbootldr) {
        bootDir = newDir("xbootldr");
        if (!mountFs(xbootldr->path, bootDir, "vfat", false)) fail("Couldn’t open Zirah’s start-up partition " + xbootldr->path + ".");
    }
    const std::string ukiHome = xbootldr ? bootDir : espDir;
    // The start file, written whole before it gets its name
    run({"/bin/mkdir", "-p", ukiHome + "/EFI/Linux"});
    const std::string target = ukiHome + "/EFI/Linux/zirah_" + src.version + ".efi";
    const Result cp = run({"/bin/cp", "--", src.uki, target + ".new"});
    if (cp.status != 0 || rename((target + ".new").c_str(), target.c_str()) != 0)
        fail("Zirah’s start file couldn’t be written (" + lastWords(cp) + "). Is the start-up partition full?");
    // The mark that this is an installed disk, not the USB stick: at this
    // computer's first start the initrd makes the data partition encrypted
    // and locks it to the security chip (mkosi.images/initrd/…/sealed:
    // zirah-data-partition). A plain file on the start files' partition,
    // which the initrd reads as data (zirah-start-files); not a systemd
    // credential any more, which systemd-stub would measure into PCR 12, the
    // chip's "nothing added at start". Repair writes it again (and removes
    // the credential an older Zirah left); nothing else removes it.
    run({"/bin/mkdir", "-p", ukiHome + "/loader/zirah"});
    // "Choose my own" adds Your files' kind and size, and the places, a line each
    if (!writeText(ukiHome + "/" + kInstalledMark,
                   "Zirah was installed on this disk by Install Zirah: its data partition is encrypted.\n" + extra.mark))
        fail("The start-up partition couldn’t be written to. Is it full?");
    unlink((ukiHome + "/" + kOldMark).c_str());
    // What the stick carries to the computer (install's "carry"), beside the mark,
    // and the check of this computer (with an add-on tried from the stick)
    writeCarry(ukiHome);
    writeCheck(ukiHome, src.version);
    progress("bootsetup", from + (to - from) / 4, 25, "Installing the start menu");

    // systemd-boot's own files (\EFI\systemd) and the menu's folders. It
    // also puts itself in the firmware's fallback place, \EFI\BOOT, which
    // gets shim below, or Windows' own file back beside Windows.
    const std::string fallbackName = std::string("BOOT") + (arch().efi == std::string("aa64") ? "AA64" : "X64") + ".EFI";
    const std::string fallback = findPathCi(espDir, {"EFI", "BOOT", fallbackName});
    std::string keep;
    if (besideWindows && !fallback.empty() && readFile(fallback, 8 << 20).find("#### LoaderInfo: systemd-boot") == std::string::npos) {
        keep = g_work + "/fallback.efi";
        run({"/bin/cp", "--", fallback, keep});
        // Windows' own copy, when Windows is gone, gets Zirah's chain instead
        const std::string bootmgfw = findPathCi(espDir, {"EFI", "Microsoft", "Boot", "bootmgfw.efi"});
        if (extra.windowsGone && !bootmgfw.empty() && readFile(fallback, 8 << 20) == readFile(bootmgfw, 8 << 20)) {
            unlink(keep.c_str());
            keep.clear();
        }
    }
    // Windows removed ("Choose my own"): its start files go too, so the menu
    // doesn't offer a Windows that isn't there
    if (extra.windowsGone)
        if (const std::string ms = findPathCi(espDir, {"EFI", "Microsoft"}); !ms.empty()) run({"/bin/rm", "-rf", "--one-file-system", "--", ms});
    std::vector<std::string> args{need("bootctl", "systemd-boot"), "install", "--esp-path=" + espDir, "--no-variables",
                                  "--make-entry-directory=no", "--graceful"};
    if (xbootldr) args.push_back("--boot-path=" + bootDir);
    std::vector<std::string> bcEnv;
    if (g_test) bcEnv = {"SYSTEMD_RELAX_ESP_CHECKS=1", "SYSTEMD_RELAX_XBOOTLDR_CHECKS=1"};
    // With no start-up partition of its own, the new disk's ESP is its $BOOT
    // too. Left to itself bootctl would look for one at /boot, which on the
    // stick is the stick's own ESP, mounted on demand
    // (systemd-gpt-auto-generator): when that mount fails or races its
    // 2-minute unmount, bootctl stops ("Failed to determine block device node
    // of /boot", 16 Dec, the x86-64 install test) and the install fails at
    // 93%. A path given this way is taken as it is, without bootctl's checks.
    if (!xbootldr) bcEnv.push_back("SYSTEMD_XBOOTLDR_PATH=" + espDir);
    const Result bc = run(args, {}, bcEnv);
    if (bc.status != 0) fail("The start menu (systemd-boot) couldn’t be installed: " + lastWords(bc));
    // The chain Secure Boot starts through: Debian's shim, which starts
    // MokManager when a key waits to be enrolled and otherwise Debian's
    // systemd-boot, which starts Zirah's start files only if shim says their
    // signature is good (Zirah's key, enrolled once with MokManager). Zirah's
    // own copy in \EFI\zirah, where the firmware's entry points, with the
    // key's certificate beside it (for MokManager's "Enroll key from disk",
    // should the blue screen's request be lost). The firmware's fallback place
    // gets the same chain on a disk of Zirah's own; beside Windows it stays
    // Windows' (and gets the chain only when Windows had none there).
    const std::string zirahDir = espDir + "/EFI/zirah";
    putChain(zirahDir, "shim" + std::string(arch().efi) + ".efi");
    if (exists(kMokKey)) putFile(kMokKey, zirahDir + "/zirah-mok.der");
    if (!keep.empty()) {
        putFile(keep, fallback);
    } else {
        const std::string bootDirEfi = findPathCi(espDir, {"EFI", "BOOT"});
        putChain(bootDirEfi.empty() ? espDir + "/EFI/BOOT" : bootDirEfi, fallback.empty() ? fallbackName : fallback.substr(fallback.rfind('/') + 1));
    }
    // The menu: start the newest Zirah at once; hold Space for the menu.
    // Beside Windows it shows for 5 seconds, with Windows in it.
    run({"/bin/mkdir", "-p", espDir + "/loader"});
    const std::string conf = std::string("# Zirah's start menu (Install Zirah). The newest Zirah starts")
                             + (besideWindows ? " after 5 seconds;\n# the other systems on the disk are in the menu.\ntimeout 5\n" : ";\n# hold Space while the computer starts for the menu.\ntimeout 0\n")
                             + "default zirah_*\neditor no\n";
    if (!writeText(espDir + "/loader/loader.conf", conf)) fail("The start menu’s settings couldn’t be written.");
    // Other Linux systems that stay: systemd-boot finds Windows by itself, not them
    if (!extra.others.empty())
        if (const std::string efiDir = findCi(espDir, "EFI"); !efiDir.empty())
            if (DIR *dd = opendir(efiDir.c_str())) {
                std::vector<std::pair<std::string, std::string>> entries;
                while (dirent *e = readdir(dd)) {
                    const std::string n = e->d_name, l = lower(n);
                    if (n[0] == '.' || l == "boot" || l == "microsoft" || l == "systemd" || l == "linux" || l == "zirah") continue;
                    if (!std::regex_match(n, std::regex("^[A-Za-z0-9._-]{1,32}$")) || !isDir(efiDir + "/" + n)) continue;
                    std::string loader;
                    const std::string title = otherEntry(efiDir + "/" + n, extra.others, loader);
                    if (!title.empty()) entries.emplace_back(l, "title " + title + "\nefi /EFI/" + n + "/" + baseName(loader) + "\n");
                }
                closedir(dd);
                if (!entries.empty()) run({"/bin/mkdir", "-p", espDir + "/loader/entries"});
                for (const auto &[name, text] : entries) writeText(espDir + "/loader/entries/zirah-also-" + name + ".conf", text);
            }
    if (xbootldr) unmount(bootDir);
    unmount(espDir);
    progress("bootsetup", from + (to - from) / 2, 50, "Adding Zirah to the computer’s start list");

    // The firmware's own list: an entry for Zirah's shim, first
    const bool efi = isDir("/sys/firmware/efi");
    if (g_test || !efi) {
        progress("bootsetup", from + (to - from) * 3 / 4, 75, g_test ? "Test run: the computer’s start list is left alone" : "This computer has no UEFI start list");
    } else if (const std::string eb = tool("efibootmgr"); eb.empty()) {
        if (besideWindows) fail("efibootmgr isn’t on this system, so Zirah can’t add itself to the computer’s start list. Windows is as it was, only smaller; Zirah is on the disk but won’t start yet.");
        progress("bootsetup", from + (to - from) * 3 / 4, 75, "efibootmgr is missing: the computer finds Zirah by itself, as the disk’s only system");
    } else {
        // Zirah's older entries for this same partition go first
        const Result list = run({eb, "-v"});
        static const std::regex entry("^Boot([0-9A-Fa-f]{4})\\*?\\s+Zirah\\s.*$");
        size_t pos = 0;
        while (pos < list.out.size()) {
            size_t nl = list.out.find('\n', pos);
            if (nl == std::string::npos) nl = list.out.size();
            const std::string line = list.out.substr(pos, nl - pos);
            pos = nl + 1;
            std::smatch m;
            if (std::regex_match(line, m, entry) && lower(line).find(esp.uuid) != std::string::npos) run({eb, "-q", "-b", m[1].str(), "-B"});
            // Windows' own, when it was removed
            static const std::regex any("^Boot([0-9A-Fa-f]{4})\\*?\\s.*$");
            if (extra.windowsGone && std::regex_match(line, m, any) && lower(line).find(esp.uuid) != std::string::npos &&
                lower(line).find("\\efi\\microsoft\\boot\\bootmgfw.efi") != std::string::npos)
                run({eb, "-q", "-b", m[1].str(), "-B"});
        }
        const std::string loader = std::string("\\EFI\\zirah\\shim") + arch().efi + ".efi";
        const Result r = run({eb, "-q", "--create", "--disk", disk.path, "--part", std::to_string(esp.number), "--label", "Zirah", "--loader", loader});
        if (r.status != 0) fail("Zirah couldn’t add itself to the computer’s start list: " + lastWords(r));
    }

    // Secure Boot: Zirah's key, queued for the blue screen with the one-time
    // code, whenever the firmware can do Secure Boot, on or off now: with it
    // off, MokManager still asks at the next start (shim runs it for a waiting
    // key either way), so turning Secure Boot on later just works. Only
    // firmware without Secure Boot gets nothing (the user's decision, 3 Dec 2026).
    g_mok = "none";
    if (!g_test && efi && secureBootCapable()) {
        if (!exists(kMokKey)) {
            g_mok = "nokey";
            progress("bootsetup", to, 100, secureBootOn() ? "Zirah’s Secure Boot key isn’t on this stick: turn Secure Boot off to start Zirah"
                                                          : "Zirah’s Secure Boot key isn’t on this stick: keep Secure Boot off");
        } else if (code.empty()) {
            progress("bootsetup", to, 100, "No one-time code was given, so Zirah’s key wasn’t queued for the blue screen");
        } else {
            queueMokKey(code);
        }
    }
    progress("bootsetup", to, 100, "Start-up set");
}

// File systems a person's files can be copied onto (Repair's "Copy your
// files"), as blkid names them
bool canHoldFiles(const std::string &fs)
{
    static const std::set<std::string> ok{"vfat", "exfat", "ntfs", "ext4", "ext3", "ext2", "btrfs", "xfs"};
    return ok.count(fs) > 0;
}
bool mountForFiles(const Part &p, const std::string &dir, bool readOnly);
std::string osName(const std::string &root);

// How full each partition is that could take a copy of a person's files,
// looked at read-only (a drive plugged in for Repair's "Copy your files")
void measure(Disk &d)
{
    const ArchTypes &a = arch();
    for (Part &p : d.parts) {
        if (p.used >= 0 && p.free >= 0) continue;
        if (!canHoldFiles(p.fs) || p.type == kEsp || p.type == kXbootldr || p.type == a.usr || p.type == a.verity || p.type == a.sig) continue;
        const std::string dir = newDir("m-" + p.name);
        if (!mountForFiles(p, dir, true)) continue;
        struct statvfs sv{};
        if (statvfs(dir.c_str(), &sv) == 0) {
            p.used = (long long)((sv.f_blocks - sv.f_bfree) * sv.f_frsize);
            p.free = (long long)(u64(sv.f_bavail) * sv.f_frsize);
        }
        if (p.fs != "vfat" && p.fs != "exfat" && p.fs != "ntfs") p.system = osName(dir);
        unmount(dir);
    }
}

// ---- what each part is ("Choose my own") ----

// Marked the way Zirah marks its own parts (the Discoverable Partitions
// types): Zirah's first start would take it for its own (systemd-repart
// matches parts by type), or mount it (systemd-gpt-auto-generator: /home,
// /srv, /var, /tmp, a second start-up partition). Swap isn't here: Zirah
// starts with systemd.swap=no.
bool markedLikeZirah(const Part &p)
{
    const ArchTypes &a = arch();
    return p.type == a.usr || p.type == a.verity || p.type == a.sig || p.type == a.root || p.type == kXbootldr || p.type == kHome ||
           p.type == kSrv || p.type == kVar || p.type == kTmp;
}
// For the app: esp, msr, winre, windows, bitlocker, conflict, swap, linux, data, other
std::string roleOf(const Part &p, const Windows &w)
{
    if (markedLikeZirah(p)) return "conflict";
    if (p.type == kEsp) return "esp";
    if (p.type == kMsr) return "msr";
    if (p.type == kWinRe) return "winre";
    if (p.fs == "BitLocker") return "bitlocker";
    if (w.found && p.path == w.partition) return "windows";
    if (p.type == kSwap || p.fs == "swap") return "swap";
    if (!p.system.empty()) return "linux";
    return p.fs.empty() ? "other" : "data";
}
// Why "Choose my own" can't be used on a disk ("" if it can)
std::string ownWhy(const Disk &d, bool isBoot)
{
    if (isBoot) return "Zirah runs from this disk.";
    if (d.readOnly) return "This disk is read-only.";
    if (d.size < g_minBytes) return "This disk is too small: Zirah needs " + gb(g_minBytes) + ".";
    if (d.pttype != "gpt" && !d.parts.empty()) return "This disk starts the old way (MBR): only “Erase the disk” can install Zirah on it.";
    return {};
}

// ---- the commands ----

// How big the stick's start file is (as findSource() would copy it), so the
// app can tell whether a start-up partition that stays has room for two of
// them; 0 if it can't be read
u64 stickUkiBytes()
{
    try {
        Disk disk;
        if (g_test) {
            disk.path = g_testSource;
        } else {
            struct stat st{};
            if (stat("/usr", &st) != 0 || major(st.st_dev) == 0) return 0;
            std::set<std::string> under;
            wholeDisks("/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev)), under);
            if (under.size() != 1) return 0;
            disk.path = *under.begin();
        }
        disk.name = sysName(disk.path);
        readTable(disk);
        for (const Part &p : disk.parts) {
            if (p.type != kEsp) continue;
            const std::string dir = newDir("uki-" + p.name);
            if (!mountFs(p.path, dir, "vfat", true)) continue;
            u64 biggest = 0;
            const std::string linuxDir = findPathCi(dir, {"EFI", "Linux"});
            if (DIR *d = linuxDir.empty() ? nullptr : opendir(linuxDir.c_str())) {
                while (dirent *e = readdir(d)) {
                    if (lower(e->d_name).rfind("zirah_", 0) != 0) continue;
                    struct stat st{};
                    if (stat((linuxDir + "/" + e->d_name).c_str(), &st) == 0) biggest = std::max(biggest, u64(st.st_size));
                }
                closedir(d);
            }
            unmount(dir);
            if (biggest) return biggest;
        }
    } catch (const Failure &) {
    }
    return 0;
}

std::string disksJson()
{
    const std::set<std::string> boot = bootDisks();
    const u64 ukiBytes = stickUkiBytes();
    std::string out = "[";
    bool first = true;
    for (Disk &d : listDisks()) {
        for (Part &p : d.parts) probe(p);
        const bool isBoot = boot.count(d.path) > 0;
        Windows w;
        ZirahOnDisk f;
        if (!isBoot) {
            w = inspectWindows(d);
            measure(d);
            f = findZirah(d);
            if (!f.slots.empty()) readKernels(d, f);
            if (f.hasData) f.encrypted = f.data.fs == "crypto_LUKS";
        } else {
            f = findZirah(d);
        }
        u64 freeBytes = 0;
        for (const Gap &g : gaps(d)) freeBytes += g.size;
        // Erasing: a disk big enough that isn't the stick
        const bool canErase = !isBoot && !d.readOnly && d.size >= g_minBytes;
        // Beside Windows: Windows found and willing, and room for Zirah after shrinking it
        const u64 shrinkable = w.found && w.size > w.minKeep ? w.size - w.minKeep : 0;
        const u64 besideMax = w.gap + (w.ntfsTools ? shrinkable : 0);
        std::string why;
        if (isBoot) why = "Zirah runs from this disk.";
        else if (!w.found) why = "Windows wasn’t found on this disk.";
        else if (w.bitlocker) why = "BitLocker is on: turn it off in Windows first. Zirah can’t shrink a locked disk.";
        else if (w.hibernated) why = "Windows didn’t shut down fully (Fast Startup or hibernation). Start Windows, then hold Shift while you choose Shut down.";
        else if (!w.readable) why = "Windows’ partition couldn’t be read.";
        else if (d.pttype != "gpt") why = "This disk starts the old way (MBR); Zirah needs a GPT disk to go beside Windows.";
        else if (!f.slots.empty()) why = "Zirah is already on this disk. Use Repair, or erase the disk.";
        else if (!w.ntfsTools && w.gap < kMinBytes) why = "ntfsresize isn’t on this system (Debian package ntfs-3g), so Windows can’t be made smaller.";
        else if (besideMax < kMinBytes) why = "There isn’t room for Zirah beside Windows: it needs " + gb(kMinBytes) + ", and Windows can give " + gb(besideMax) + ".";
        else if (d.readOnly) why = "This disk is read-only.";
        const bool canBeside = why.empty();
        const std::string whyOwn = ownWhy(d, isBoot);
        const bool winShrinks = w.found && w.readable && !w.bitlocker && !w.hibernated && w.ntfsTools && w.size > w.minKeep;
        if (!first) out += ",";
        first = false;
        out += "{\"path\":" + q(d.path) + ",\"name\":" + q(d.name) + ",\"model\":" + q(d.model.empty() ? d.name : d.model) +
               ",\"size\":" + num(d.size) + ",\"removable\":" + flag(d.removable) + ",\"transport\":" + q(d.tran) +
               ",\"readOnly\":" + flag(d.readOnly) + ",\"table\":" + q(d.pttype) + ",\"isBootDisk\":" + flag(isBoot) +
               ",\"inUse\":" + flag(isBoot || inUse(d.path)) + ",\"partitions\":[";
        for (size_t i = 0; i < d.parts.size(); ++i) {
            const Part &p = d.parts[i];
            out += std::string(i ? "," : "") + "{\"path\":" + q(p.path) + ",\"number\":" + std::to_string(p.number) + ",\"fs\":" + q(p.fs) +
                   ",\"label\":" + q(p.label.empty() ? p.fsLabel : p.label) + ",\"type\":" + q(p.type) + ",\"start\":" + num(p.start) +
                   ",\"size\":" + num(p.size) + ",\"used\":" + (p.used >= 0 ? num(u64(p.used)) : "null") +
                   ",\"free\":" + (p.free >= 0 ? num(u64(p.free)) : "null") + ",\"role\":" + q(roleOf(p, w)) +
                   ",\"system\":" + q(p.system) + ",\"windowsBoot\":" + flag(p.type == kEsp && p.path == w.esp) +
                   ",\"canShrink\":" + flag(winShrinks && p.path == w.partition) + "}";
        }
        out += "],\"windows\":{\"found\":" + flag(w.found) + ",\"version\":" + q(w.found ? (w.version.empty() ? "Windows" : w.version) : "") +
               ",\"bitlocker\":" + flag(w.bitlocker) + ",\"hibernated\":" + flag(w.hibernated) + ",\"fastStartup\":" + flag(w.fastStartup) +
               ",\"partition\":" + q(w.partition) + ",\"size\":" + num(w.size) + ",\"used\":" + num(w.used) + ",\"minSize\":" + num(w.minKeep) +
               ",\"gapAfter\":" + num(w.gap) + ",\"espSize\":" + num(w.espSize) + ",\"espFree\":" + num(w.espFree) +
               ",\"readable\":" + flag(w.readable) + ",\"ntfsTools\":" + flag(w.ntfsTools) + "}";
        out += ",\"zirah\":{\"found\":" + flag(!f.slots.empty()) + ",\"versions\":[";
        for (size_t i = 0; i < f.versions.size(); ++i) out += std::string(i ? "," : "") + q(f.versions[i]);
        out += "],\"slots\":" + std::to_string(f.slots.size()) + ",\"dataBytes\":" + num(f.hasData ? f.data.size : 0) +
               ",\"encrypted\":" + flag(f.encrypted) + ",\"kernels\":[";
        for (size_t i = 0; i < f.kernels.size(); ++i)
            out += std::string(i ? "," : "") + "{\"version\":" + q(f.kernels[i].version) + ",\"triesLeft\":" + std::to_string(f.kernels[i].left) +
                   ",\"triesDone\":" + std::to_string(f.kernels[i].done) + "}";
        out += "]}";
        out += ",\"freeBytes\":" + num(freeBytes) + ",\"minBytes\":" + num(kMinBytes) + ",\"canInstall\":" + flag(canErase) +
               ",\"canInstallBeside\":" + flag(canBeside) + ",\"besideWhy\":" + q(why) + ",\"besideMaxBytes\":" + num(canBeside ? besideMax : 0) +
               ",\"canInstallOwn\":" + flag(whyOwn.empty()) + ",\"ownWhy\":" + q(whyOwn) + ",\"sector\":" + num(d.sector) +
               ",\"firstUsable\":" + num(d.firstUsable) + ",\"lastUsable\":" + num(d.lastUsable) + ",\"ukiBytes\":" + num(ukiBytes) +
               ",\"filesMinBytes\":" + num(kFilesMinBytes) + ",\"maxPlaces\":" + num(kMaxPlaces) + "}";
    }
    return out + "]";
}

// The checks every write starts with
Disk checkTarget(const std::string &path)
{
    static const std::regex shape("^/dev/[A-Za-z0-9]+$");
    if (!std::regex_match(path, shape)) fail("“" + path + "” isn’t a disk’s name.");
    Disk d = findDisk(path);
    if (d.kind == "loop" && !g_test) fail("Zirah doesn’t install onto loop devices.");
    if (bootDisks().count(d.path)) fail("Zirah runs from " + d.path + " (" + (d.model.empty() ? d.name : d.model) + "), so it can’t install onto it.");
    if (d.readOnly) fail(d.path + " is read-only.");
    if (inUse(d.path)) fail("Something on " + d.path + " is in use (mounted, swap, or part of another device). Close it, then try again.");
    for (Part &p : d.parts) probe(p);
    return d;
}

const Part *byLabel(const Disk &d, const std::string &type, const std::string &label)
{
    for (const Part &p : d.parts)
        if (p.type == type && p.label == label) return &p;
    return nullptr;
}

// Windows' partition WIN made NEWSIZE big (whole MiB): ntfsresize --check,
// a dry run, ntfsresize (it moves the files near its end inside the
// partition), then the partition itself, from the same start; the table
// read again. Beside Windows and "Choose my own".
void shrinkWindowsTo(Disk &d, const Windows &w, const Part &winRef, u64 newSize)
{
    const Part win = winRef;   // d.parts is read again below
    if (newSize >= win.size || newSize < w.minKeep)
        fail("Windows needs to keep " + gb(w.minKeep) + "; that leaves Zirah at most " + gb(w.gap + (w.size - w.minKeep)) + ".");
    const std::string nr = need("ntfsresize", "ntfs-3g");
    progress("prepare", 2, 10, "Checking Windows’ disk before making it smaller");
    Result r = run({nr, "--check", "--no-progress-bar", win.path});
    if (r.status != 0) fail("Windows’ disk needs a check first (" + lastWords(r) + "). Start Windows, let it check the disk, shut it down fully, then try again. Nothing was changed.");
    r = run({nr, "--no-action", "--no-progress-bar", "--size", std::to_string(newSize), win.path}, "y\n");
    if (r.status != 0) fail("Windows can’t be made that small (" + lastWords(r) + "). Nothing was changed.");
    progress("prepare", 4, 30, "Making Windows smaller: " + gb(w.size) + " → " + gb(newSize));
    r = run({nr, "--no-progress-bar", "--size", std::to_string(newSize), win.path}, "y\n");
    if (r.status != 0) fail("Making Windows smaller failed: " + lastWords(r) + ". Windows checks its disk at its next start.");
    // Then its partition, from the same start
    r = run({need("sfdisk", "fdisk"), "--no-reread", "-N", std::to_string(win.number), d.path},
            "," + std::to_string(newSize / d.sector) + "\n");
    Disk after = d;
    readTable(after);
    const Part *now = nullptr;
    for (const Part &p : after.parts) if (p.number == win.number) now = &p;
    if (r.status != 0 || !now || now->start != win.start || now->size != newSize)
        fail("Windows was made smaller, but its partition couldn’t follow (" + lastWords(r) + "). Windows still starts; nothing else was changed.");
    run({need("partx", "util-linux"), "-u", d.path});
    settle();
    readTable(d);
    for (Part &p : d.parts) probe(p);
}

// ---- Swap (0.9.6) ----
// Zirah's swap part sits at the end of Zirah's room, right after the room
// Your files gets at the first start (so Disks can give it to Your files,
// or take it back), and before "Choose my own"'s places. It's made blank
// here, with "no-auto" (GUID:63) so nothing would turn it on by its type;
// every start encrypts it with a new random key and makes it swap
// (zirah-parts-helper swap-start, zirah-swap.service), so nothing in it
// survives a restart. The first start takes its PARTUUID from the mark's
// "swap=" line, once, into the encrypted data partition; only that part is
// ever used. zram (systemd-zram-generator) is used first, the swap part
// takes what overflows.
std::string newUuid();
// The computer's memory as it was sold, in the app's GB: MemTotal (a little
// less than what's fitted: 15.6 GiB on a 16 GB laptop) up to whole GiB, then
// that many GB. So a 16 GB laptop's swap part is "16 GB", as the app says.
u64 memoryBytes()
{
    const std::string m = readFile("/proc/meminfo", 8192);
    const size_t at = m.find("MemTotal:");
    if (at == std::string::npos) return 0;
    return roundUp(std::strtoull(m.c_str() + at + 9, nullptr, 10) * 1024, GiB) / GiB * 1'000'000'000ull;
}
// Zirah's choice: as big as the memory, at most a quarter of the disk and
// what leaves Your files its least (spare, whole MiB); none under 1 GB. The
// part is this, up to whole MiB (which spare, in whole MiB, still holds).
u64 swapChoice(u64 diskSize, u64 spare)
{
    const u64 s = std::min({memoryBytes(), diskSize / 4, spare / MiB * MiB});
    return s < kSwapMinBytes ? 0 : s;
}
// The size the person chose (the "swap=" line: 0, or 1 GB up to Zirah's
// choice), or Zirah's choice; then up to whole MiB, as the part will be
u64 swapAsked(u64 choice)
{
    for (auto it = g_input.rbegin(); it != g_input.rend(); ++it) {
        if (it->first != "swap") continue;
        if (!std::regex_match(it->second, std::regex("^[0-9]{1,16}$"))) fail("The swap part’s size isn’t a number.");
        const u64 v = std::strtoull(it->second.c_str(), nullptr, 10);
        if (v != 0 && v < kSwapMinBytes) fail("A swap part needs at least 1 GB, or none.");
        if (v > choice) fail("The swap part can be at most " + gb(choice) + " here. Nothing was changed.");
        return roundUp(v, MiB);
    }
    return roundUp(choice, MiB);
}
// A new swap part made blank: no signature that anything would find
// (swap-start refuses a part where something is found)
void blankSwap(const std::string &path)
{
    run({need("wipefs", "util-linux"), "-a", "-q", path});
    const int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        const std::vector<char> zero(MiB, 0);
        bool ok = write(fd, zero.data(), zero.size()) == ssize_t(zero.size());
        ok = fsync(fd) == 0 && ok;
        close(fd);
        if (!ok) fail("The new swap part " + path + " couldn’t be written.");
    }
    // -D: only what is in the part, not its entry in the partition table
    const Result r = run({need("blkid", "util-linux"), "-p", "-D", path});
    if (r.status != 2) fail("The new swap part " + path + " couldn’t be made blank (" + lastWords(r) + ").");
}
// Erase and beside Windows: the swap part at the end of the room after copy
// B (systemd-repart has no way to put a part at an area's end). Its PARTUUID.
std::string addSwapPart(Disk &d, const Part &sigB, u64 bytes)
{
    const u64 from = sigB.start + sigB.size;
    Gap room{0, 0};
    for (const Gap &g : gaps(d))
        if (g.start >= from && g.start < from + 2 * MiB) room = g;
    const u64 end = (room.start + room.size) / MiB * MiB;
    if (room.size == 0 || end < roundUp(from, MiB) + kFilesMinBytes + bytes)
        fail("There’s no room for the swap part after Zirah’s copies.");
    const std::string uuid = newUuid(), sf = need("sfdisk", "fdisk"), px = need("partx", "util-linux");
    const Result r = run({sf, "--no-reread", "--append", d.path},
                         "start=" + num((end - bytes) / d.sector) + ", size=" + num(bytes / d.sector) + ", type=" + kSwap +
                             ", uuid=" + uuid + ", name=\"zirah-swap\", attrs=\"GUID:63\"\n");
    if (r.status != 0) fail("The swap part couldn’t be added to the partition table (" + lastWords(r) + ").");
    run({px, "-a", d.path});
    settle();
    readTable(d);
    const Part *made = nullptr;
    for (const Part &p : d.parts) if (p.uuid == uuid) made = &p;
    if (!made) fail("The swap part isn’t in the partition table as written.");
    if (!exists("/sys/class/block/" + made->name)) run({px, "-a", "--nr", std::to_string(made->number), d.path});
    for (int i = 0; i < 40 && !exists(made->path); ++i) usleep(250 * 1000);
    if (!exists(made->path)) fail(made->path + " didn’t appear.");
    blankSwap(made->path);
    return uuid;
}

int install(const std::string &diskPath, const std::string &mode, const std::string &bytesArg, const std::string &code)
{
    if (mode != "erase" && mode != "beside") fail("Choose erase or beside.");
    if (!std::regex_match(bytesArg, std::regex("^[0-9]{1,16}$"))) fail("The size for Zirah isn’t a number of bytes.");
    if (!std::regex_match(code, std::regex("^[0-9]{6}$"))) fail("The one-time code must be 6 digits.");
    const bool beside = mode == "beside";
    progress("prepare", 0, 0, "Looking at the disk");
    Disk d = checkTarget(diskPath);
    if (d.size < g_minBytes) fail(d.path + " is too small: Zirah needs " + gb(g_minBytes) + ", it has " + gb(d.size) + ".");
    const std::string repart = need("systemd-repart", "systemd-repart");
    need("bootctl", "systemd-boot");
    need("sfdisk", "fdisk");
    const ArchTypes &a = arch();
    const Source src = findSource();
    if (src.usr.size > kUsrBytes * 4) fail("The stick’s system is larger than Zirah’s place for it.");
    const u64 usrBytes = std::max(kUsrBytes, roundUp(src.usr.size, MiB));
    const u64 verityBytes = std::max(kVerityBytes, roundUp(src.verity.size, MiB));
    const u64 sigBytes = std::max(kSigBytes, roundUp(src.sig.size, 4096));

    // Swap: Zirah's choice for a room this big (with its start-up part or
    // not), or less, or none (the "swap=" line); checked before any change
    const u64 copiesBytes = 2 * (usrBytes + verityBytes + roundUp(sigBytes, MiB));
    auto decideSwap = [&](u64 room, bool bootPart) {
        const u64 need = (bootPart ? kBootBytes : 0) + copiesBytes + kFilesMinBytes + kFilesSlack + 8 * MiB;
        return swapAsked(swapChoice(d.size, room > need ? room - need : 0));
    };
    u64 swapBytes = beside ? 0 : decideSwap(d.size, true);

    // Beside Windows: Windows' checks, then room for Zirah by shrinking it
    bool needXbootldr = false;
    std::string windowsEsp;   // Windows' ESP (a path: the partition list is read again after shrinking)
    if (beside) {
        const Windows w = inspectWindows(d);
        if (!w.found) fail("Windows wasn’t found on " + d.path + ", so there’s nothing to go beside.");
        if (w.bitlocker) fail("BitLocker is on. Turn it off in Windows first: Zirah can’t shrink a locked disk.");
        if (w.hibernated) fail("Windows didn’t shut down fully (Fast Startup or hibernation). Start Windows, then hold Shift while you choose Shut down.");
        if (!w.readable) fail("Windows’ partition couldn’t be read, so it isn’t touched.");
        if (d.pttype != "gpt") fail("This disk starts the old way (MBR); Zirah goes beside Windows only on GPT disks.");
        if (!findZirah(d).slots.empty()) fail("Zirah is already on this disk. Use Repair, or erase the disk.");
        const u64 want = std::strtoull(bytesArg.c_str(), nullptr, 10);
        if (want < kMinBytes) fail("Zirah needs at least " + gb(kMinBytes) + ".");
        const Part *win = nullptr;
        for (const Part &p : d.parts) if (p.path == w.partition) win = &p;
        if (!win) fail("Windows’ partition went missing.");
        windowsEsp = w.esp;
        if (windowsEsp.empty())
            for (const Part &p : d.parts) if (p.type == kEsp) { windowsEsp = p.path; break; }
        // Zirah's start files go on Windows' ESP when it has room, else on their own XBOOTLDR
        needXbootldr = !windowsEsp.empty() && w.espFree < 2 * src.ukiBytes + 32 * MiB;
        swapBytes = decideSwap(want, windowsEsp.empty() || needXbootldr);
        const u64 shrink = want > w.gap ? roundUp(want - w.gap, MiB) : 0;
        if (shrink > 0) {
            if (shrink >= win->size)
                fail("Windows needs to keep " + gb(w.minKeep) + "; that leaves Zirah at most " + gb(w.gap + (w.size - w.minKeep)) + ".");
            shrinkWindowsTo(d, w, *win, (win->size - shrink) / MiB * MiB);
        }
        progress("prepare", 6, 50, "Windows has room for Zirah beside it");
    }

    // The layout, for systemd-repart: definitions in a folder of their own
    const std::string defs = newDir("repart.d");
    auto def = [&](const std::string &file, const std::string &body) {
        if (!writeText(defs + "/" + file, "[Partition]\n" + body)) fail("The disk’s layout couldn’t be written down.");
    };
    if (!beside || windowsEsp.empty()) def("10-esp.conf", "Type=esp\nLabel=ESP\nFormat=vfat\nSizeMinBytes=1G\nSizeMaxBytes=1G\n");
    if (beside && needXbootldr) def("11-xbootldr.conf", "Type=xbootldr\nLabel=zirah-boot\nFormat=vfat\nSizeMinBytes=1G\nSizeMaxBytes=1G\n");
    const std::string ro = (src.usr.attrs.find("GUID:60") != std::string::npos) ? "ReadOnly=yes\n" : "";
    def("20-usr-a.conf", "Type=usr\nLabel=" + src.usr.label + "\nUUID=" + src.usr.uuid + "\nCopyBlocks=" + src.usr.path +
                             "\nSizeMinBytes=" + num(usrBytes) + "\nSizeMaxBytes=" + num(usrBytes) + "\n" + ro);
    def("21-usr-a-verity.conf", "Type=usr-verity\nLabel=" + src.verity.label + "\nUUID=" + src.verity.uuid + "\nCopyBlocks=" + src.verity.path +
                                    "\nSizeMinBytes=" + num(verityBytes) + "\nSizeMaxBytes=" + num(verityBytes) + "\n" + ro);
    def("22-usr-a-verity-sig.conf", "Type=usr-verity-sig\nLabel=" + src.sig.label + "\nUUID=" + src.sig.uuid + "\nCopyBlocks=" + src.sig.path +
                                        "\nSizeMinBytes=" + num(sigBytes) + "\nSizeMaxBytes=" + num(sigBytes) + "\n" + ro);
    def("30-usr-b.conf", "Type=usr\nLabel=_empty\nGrowFileSystem=no\nSizeMinBytes=" + num(usrBytes) + "\nSizeMaxBytes=" + num(usrBytes) + "\n");
    def("31-usr-b-verity.conf", "Type=usr-verity\nLabel=_empty\nSizeMinBytes=" + num(verityBytes) + "\nSizeMaxBytes=" + num(verityBytes) + "\n");
    def("32-usr-b-verity-sig.conf", "Type=usr-verity-sig\nLabel=_empty\nSizeMinBytes=" + num(sigBytes) + "\nSizeMaxBytes=" + num(sigBytes) + "\n");

    // Erasing: one last look that nothing on it is in use, then the new table
    if (inUse(d.path)) fail("Something on " + d.path + " came into use. Nothing was changed.");
    progress("prepare", 8, 100, beside ? "Making room: a start-up part and two places for Zirah" : "Erasing the disk and making room for Zirah");
    const u64 copyBytes = src.usr.size + src.verity.size + src.sig.size;
    const u64 writtenBefore = ioCounters(d.path).second;
    auto copyTick = [&] {
        const u64 w = ioCounters(d.path).second - writtenBefore;
        const int sp = copyBytes ? int(std::min<u64>(99, w * 100 / copyBytes)) : 50;
        progress("copy", 8 + 64 * sp / 100, sp, "Copying Zirah " + src.version);
    };
    progress("copy", 8, 0, "Copying Zirah " + src.version);
    const Result r = run({repart, "--dry-run=no", "--definitions=" + defs, beside ? "--empty=refuse" : "--empty=force", "--seed=random",
                          "--pretty=no", "--no-pager", d.path},
                         {}, {}, copyTick);
    if (r.status != 0)
        fail(std::string(beside ? "The new partitions couldn’t be made beside Windows: " : "The disk couldn’t be laid out: ") + lastWords(r));
    settle();
    readTable(d);
    const Part *usr = byLabel(d, a.usr, src.usr.label), *verity = byLabel(d, a.verity, src.verity.label), *sig = byLabel(d, a.sig, src.sig.label);
    if (!usr || !verity || !sig || !byLabel(d, a.usr, "_empty") || !byLabel(d, a.verity, "_empty") || !byLabel(d, a.sig, "_empty"))
        fail("The new partitions aren’t all there after laying out the disk.");
    progress("copy", 72, 100, "Copied, with room for a spare copy");

    checkCopy(src, *usr, *verity, *sig, d.path, 72, 92);

    const Part *esp = nullptr, *xb = nullptr;
    for (const Part &p : d.parts) {
        if (p.type == kEsp && (beside ? (!windowsEsp.empty() && p.path == windowsEsp) : p.label == "ESP")) esp = &p;
        if (p.type == kXbootldr && p.label == "zirah-boot") xb = &p;
    }
    if (!esp)
        for (const Part &p : d.parts) if (p.type == kEsp) { esp = &p; break; }
    if (!esp) fail("There’s no start-up partition on the disk.");
    // The swap part, at the end of the room (its number comes after the others)
    StartExtras extra;
    if (swapBytes > 0) {
        const std::string espPath = esp->path, xbPath = xb ? xb->path : "";
        const Part *sigB = byLabel(d, a.sig, "_empty");
        if (!sigB) fail("Zirah’s spare copy went missing.");
        extra.mark = "swap=" + addSwapPart(d, *sigB, swapBytes) + "\n";
        esp = xb = nullptr;   // the table was read again
        for (const Part &p : d.parts) {
            if (p.path == espPath) esp = &p;
            if (!xbPath.empty() && p.path == xbPath) xb = &p;
        }
        if (!esp) fail("There’s no start-up partition on the disk.");
    }
    setUpStart(d, src, *esp, xb, beside, code, 92, 99, extra);
    progress("done", 100, 100, "Zirah " + src.version + " is on " + (d.model.empty() ? d.path : d.model));
    emit("{\"ok\":true,\"version\":" + q(src.version) + ",\"disk\":" + q(d.path) + ",\"mok\":" + q(g_mok) + carriedJson() + "}");
    return 0;
}

// ---- "Choose my own" (install DISK own 0 MOKCODE [carry]) ----

struct OwnPlace { std::string kind, name; u64 bytes = 0; };
struct OwnLayout
{
    std::set<int> remove;
    int shrinkPart = 0;
    u64 shrinkTo = 0, room = 0, files = 0;   // files 0: all the room left
    u64 swap = 0;                            // the swap part (0: none)
    bool roomSet = false, swapSet = false;   // swap not set: Zirah's choice
    std::string format = "ext4";
    std::vector<OwnPlace> places;
};
u64 bytesOf(const std::string &s, const std::string &what)
{
    if (!std::regex_match(s, std::regex("^[0-9]{1,16}$"))) fail(what + " isn’t a number.");
    return std::strtoull(s.c_str(), nullptr, 10);
}
// The first `n` characters of UTF-8 text (exFAT's label: 15), as Disks cuts them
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
// A place's name, by Disks' rules (zirah-parts-helper checkName)
std::string placeName(const std::string &raw)
{
    const std::string n = trim(raw);
    if (n.empty() || n.size() > 64) fail("Give each place a name of up to 40 letters.");
    if (n[0] == '.') fail("A place’s name can’t start with a dot.");
    for (unsigned char c : n)
        if (c < 0x20 || c == '/' || c == '"' || c == '\\' || c == 0x7F) fail("A place’s name can’t have / \\ or \" in it.");
    return n;
}
OwnLayout readLayout()
{
    OwnLayout l;
    for (const auto &[key, value] : g_input) {
        if (key == "remove") {
            l.remove.insert(int(bytesOf(value, "A part’s number") & 0x7fffffff));
        } else if (key == "shrink") {
            const size_t sp = value.find(' ');
            if (sp == std::string::npos) fail("Making Windows smaller needs its part’s number and a size.");
            l.shrinkPart = int(bytesOf(value.substr(0, sp), "A part’s number") & 0x7fffffff);
            l.shrinkTo = bytesOf(value.substr(sp + 1), "Windows’ new size") / MiB * MiB;
        } else if (key == "room") {
            l.room = bytesOf(value, "Zirah’s room");
            l.roomSet = true;
        } else if (key == "format") {
            if (value != "ext4" && value != "btrfs" && value != "xfs") fail("Your files is ext4, btrfs or XFS.");
            l.format = value;
        } else if (key == "swap") {
            // Any size (the app's GB, up to whole MiB), or 0 for none
            l.swap = roundUp(bytesOf(value, "The swap part’s size"), MiB);
            if (l.swap != 0 && l.swap < roundUp(kSwapMinBytes, MiB)) fail("A swap part needs at least 1 GB, or none.");
            l.swapSet = true;
        } else if (key == "files") {
            // Up to whole MiB: the app counts in GB (30 GB is 30,000,000,000
            // bytes), and rounding down would take it under the least
            l.files = roundUp(bytesOf(value, "Your files’ size"), MiB);
        } else if (key == "place") {
            const size_t a = value.find(' '), b = a == std::string::npos ? a : value.find(' ', a + 1);
            if (b == std::string::npos) fail("A place needs a kind, a size and a name.");
            OwnPlace p{value.substr(0, a), placeName(value.substr(b + 1)), roundUp(bytesOf(value.substr(a + 1, b - a - 1), "A place’s size"), MiB)};
            if (p.kind != "zirah" && p.kind != "shared") fail("A place is “zirah” (encrypted) or “shared” (exFAT).");
            if (p.bytes < 1'000'000'000ull) fail("A place needs at least 1 GB.");   // the app's GB, as Your files
            for (const OwnPlace &o : l.places)
                if (lower(o.name) == lower(p.name)) fail("Two places can’t have the same name: “" + p.name + "”.");
            l.places.push_back(p);
        }
    }
    if (!l.roomSet) fail("Which room Zirah may use wasn’t said.");
    if (l.places.size() > kMaxPlaces) fail("At most " + std::to_string(kMaxPlaces) + " extra places can be made while installing; Disks makes more later.");
    return l;
}
std::string newUuid()
{
    unsigned char raw[16];
    if (getrandom(raw, sizeof raw, 0) != sizeof raw) fail("No random numbers for a new part’s ID.");
    raw[6] = (raw[6] & 0x0F) | 0x40;
    raw[8] = (raw[8] & 0x3F) | 0x80;
    char s[40];
    std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", raw[0], raw[1], raw[2], raw[3], raw[4], raw[5],
                  raw[6], raw[7], raw[8], raw[9], raw[10], raw[11], raw[12], raw[13], raw[14], raw[15]);
    return s;
}

// Your files isn't made here: the installed Zirah's first start makes it
// (encrypted, locked to the chip), as it does after Erase and beside
// Windows. The mark tells it the kind (format=) and where it goes: its
// systemd-repart puts a new part into the smallest empty piece of the disk
// it fits in, so Your files asks for its whole piece (files-min, and with a
// size of its own files-max and the rest as padding after it, files-pad),
// less 16 MiB, and no other empty piece may be just that big. Later starts
// keep files-max, so the empty space after it stays empty until Disks
// grows Your files into it.
int installOwn(const std::string &diskPath, const std::string &code)
{
    if (!std::regex_match(code, std::regex("^[0-9]{6}$"))) fail("The one-time code must be 6 digits.");
    OwnLayout l = readLayout();
    progress("prepare", 0, 0, "Looking at the disk");
    Disk d = checkTarget(diskPath);
    if (d.size < g_minBytes) fail(d.path + " is too small: Zirah needs " + gb(g_minBytes) + ", it has " + gb(d.size) + ".");
    const std::string sf = need("sfdisk", "fdisk"), px = need("partx", "util-linux"), wipefs = need("wipefs", "util-linux");
    need("bootctl", "systemd-boot");
    const std::string mkvfat = need("mkfs.vfat", "dosfstools");
    std::string mkexfat;
    for (const OwnPlace &p : l.places)
        if (p.kind == "shared") mkexfat = need("mkfs.exfat", "exfatprogs");
    const ArchTypes &a = arch();
    const Source src = findSource();
    if (src.usr.size > kUsrBytes * 4) fail("The stick’s system is larger than Zirah’s place for it.");
    const u64 usrBytes = std::max(kUsrBytes, roundUp(src.usr.size, MiB));
    const u64 verityBytes = std::max(kVerityBytes, roundUp(src.verity.size, MiB));
    const u64 sigBytes = std::max(kSigBytes, roundUp(src.sig.size, 4096));

    // A disk without parts gets a GPT; one that starts the old way (MBR) with parts can't be shared
    if (d.pttype != "gpt") {
        if (!d.parts.empty()) fail("This disk starts the old way (MBR): only “Erase the disk” can install Zirah on it. Nothing was changed.");
        const Result r = run({sf, "--no-reread", d.path}, "label: gpt\n");
        if (r.status != 0) fail("The disk couldn’t get a partition table (" + lastWords(r) + ").");
        settle();
        readTable(d);
        if (d.pttype != "gpt") fail("The disk’s new partition table didn’t read back.");
    }

    // What's there, what goes, what stays
    Windows w = inspectWindows(d);
    measure(d);
    auto byNumber = [&d](int n) -> const Part * {
        for (const Part &p : d.parts)
            if (p.number == n) return &p;
        return nullptr;
    };
    for (int n : l.remove)
        if (!byNumber(n)) fail("Part " + std::to_string(n) + " isn’t on " + d.path + ". Nothing was changed.");
    int winNumber = 0;
    if (w.found && !w.partition.empty())
        for (const Part &p : d.parts) if (p.path == w.partition) winNumber = p.number;
    const bool windowsGoes = winNumber && l.remove.count(winNumber);
    // With Windows go its reserved part and Recovery
    if (windowsGoes)
        for (const Part &p : d.parts) if (p.type == kMsr || p.type == kWinRe) l.remove.insert(p.number);
    bool othersStay = false;
    for (const Part &p : d.parts) if (!l.remove.count(p.number) && p.type != kEsp) othersStay = true;
    std::map<std::string, std::string> others;   // what stays: file system UUID → its system (menu entries)
    std::string onlySystem;
    int systems = 0;
    for (const Part &p : d.parts)
        if (!l.remove.count(p.number) && !p.system.empty()) { onlySystem = p.system; ++systems; }
    for (const Part &p : d.parts) {
        const bool goes = l.remove.count(p.number) > 0;
        if (goes && winNumber && !windowsGoes && (p.type == kMsr || p.type == kWinRe || p.path == w.esp))
            fail("Windows’ own parts stay while Windows stays (" + p.path + "). Nothing was changed.");
        if (goes && p.type == kEsp && othersStay)
            fail("A start-up partition stays while other parts stay on the disk (" + p.path + "). Nothing was changed.");
        if (!goes && markedLikeZirah(p))
            fail(p.path + " is marked the way Zirah marks its own parts, so Zirah’s first start would take it for its own. Remove it, or pick another disk. Nothing was changed.");
        if (!goes && !p.fsUuid.empty() && p.type != kEsp)
            others[p.fsUuid] = !p.system.empty() ? p.system : systems == 1 ? onlySystem : std::string();
    }
    const std::string windowsEsp = w.esp;

    // Windows made smaller: checked here, done once the whole plan is
    const Part *winPart = winNumber ? byNumber(winNumber) : nullptr;
    const bool shrinking = l.shrinkPart && winPart && l.shrinkTo < winPart->size;
    if (l.shrinkPart) {
        if (!winNumber || l.shrinkPart != winNumber) fail("Only Windows can be made smaller here. Nothing was changed.");
        if (windowsGoes) fail("Windows can’t be removed and made smaller at once. Nothing was changed.");
        if (w.bitlocker) fail("BitLocker is on. Turn it off in Windows first: Zirah can’t shrink a locked disk. Nothing was changed.");
        if (w.hibernated) fail("Windows didn’t shut down fully (Fast Startup or hibernation). Start Windows, then hold Shift while you choose Shut down. Nothing was changed.");
        if (!w.readable) fail("Windows’ partition couldn’t be read, so it isn’t made smaller. Nothing was changed.");
        if (shrinking && (l.shrinkTo < w.minKeep))
            fail("Windows needs to keep " + gb(w.minKeep) + ". Nothing was changed.");
    }

    // Zirah's start files: on a start-up partition that stays (Windows' first,
    // as beside Windows), on one of their own when it lacks room for two, or
    // on a new one when none stays. The same partition before and after the
    // changes (sfdisk --delete keeps the others' numbers).
    std::string espPath;
    for (const Part &p : d.parts) if (p.type == kEsp && !l.remove.count(p.number) && p.path == windowsEsp) espPath = p.path;
    if (espPath.empty())
        for (const Part &p : d.parts) if (p.type == kEsp && !l.remove.count(p.number)) { espPath = p.path; break; }
    bool needXb = false;
    if (!espPath.empty()) {
        const std::string dir = newDir("esp-room");
        if (!mountFs(espPath, dir, "vfat", true)) fail("The start-up partition " + espPath + " couldn’t be read. Nothing was changed.");
        struct statvfs sv{};
        const u64 free = statvfs(dir.c_str(), &sv) == 0 ? u64(sv.f_bavail) * sv.f_frsize : 0;
        unmount(dir);
        needXb = free < 2 * src.ukiBytes + 32 * MiB;
    }

    // The layout, from the room's start: start-up, copy A, copy B; the places
    // at its end; and what the first start reads (the mark's lines). Planned
    // first on the disk as it will be, so a refusal comes before any change,
    // then again on the real table once the parts are gone.
    struct NewPart { u64 start = 0, size = 0; std::string type, name, uuid, attrs, role; };
    struct Planned { std::vector<NewPart> parts; std::string mark; };
    std::vector<std::string> placeUuids;
    for (size_t i = 0; i < l.places.size(); ++i) placeUuids.push_back(newUuid());
    const std::string swapUuid = newUuid();
    const std::string ro = (src.usr.attrs.find("GUID:60") != std::string::npos) ? "GUID:60" : "";
    auto planOn = [&](const Disk &dd) -> Planned {
        Planned out;
        // The room: the empty piece that holds the byte the app named
        Gap room{0, 0};
        for (const Gap &g : gaps(dd))
            if (l.room >= g.start && l.room < g.start + g.size) room = g;
        if (room.size == 0) fail("Zirah’s room isn’t empty space on the disk. Nothing was changed.");
        if (room.size < g_minBytes) fail("Zirah needs " + gb(g_minBytes) + " in one piece; its room has " + gb(room.size) + ". Nothing was changed.");
        u64 at = roundUp(room.start, MiB);
        const u64 end = (room.start + room.size) / MiB * MiB;
        auto add = [&](u64 size, const std::string &type, const std::string &name, const std::string &uuid, const std::string &attrs,
                       const std::string &role) {
            out.parts.push_back({at, size, type, name, uuid, attrs, role});
            at = roundUp(at + size, MiB);
        };
        if (espPath.empty()) add(kBootBytes, kEsp, "ESP", "", "", "esp");
        else if (needXb) add(kBootBytes, kXbootldr, "zirah-boot", "", "", "xbootldr");
        add(usrBytes, a.usr, src.usr.label, src.usr.uuid, ro, "usr");
        add(verityBytes, a.verity, src.verity.label, src.verity.uuid, ro, "verity");
        add(sigBytes, a.sig, src.sig.label, src.sig.uuid, ro, "sig");
        add(usrBytes, a.usr, "_empty", "", "", "usr-b");
        add(verityBytes, a.verity, "_empty", "", "", "verity-b");
        add(sigBytes, a.sig, "_empty", "", "", "sig-b");
        const u64 sigBEnd = out.parts.back().start + out.parts.back().size;
        u64 placesBytes = 0;
        for (const OwnPlace &p : l.places) placesBytes += p.bytes;
        if (placesBytes > end || end - placesBytes < at + kFilesMinBytes)
            fail("The places leave Your files less than " + gb(kFilesMinBytes) + ". Make them smaller. Nothing was changed.");
        const u64 placesStart = end - placesBytes;
        // The swap part: right before the places, after Your files' room
        const u64 spare = placesStart > at + kFilesMinBytes + kFilesSlack ? placesStart - at - kFilesMinBytes - kFilesSlack : 0;
        const u64 swapBytes = l.swapSet ? l.swap : roundUp(swapChoice(dd.size, spare), MiB);
        if (swapBytes > spare)
            fail("The swap part can be at most " + gb(spare) + " here, with Your files at its least. Nothing was changed.");
        const u64 swapStart = placesStart - swapBytes;
        if (swapBytes > 0) out.parts.push_back({swapStart, swapBytes, kSwap, "zirah-swap", swapUuid, "GUID:63", "swap"});
        out.mark = "format=" + l.format + "\n";
        std::string placeLines;
        u64 pat = placesStart;
        for (size_t i = 0; i < l.places.size(); ++i) {
            const OwnPlace &p = l.places[i];
            out.parts.push_back({pat, p.bytes, p.kind == "zirah" ? kLinux : kMsData, p.name, placeUuids[i], "", "place-" + p.kind});
            placeLines += "place=" + placeUuids[i] + " " + p.kind + " " + p.name + "\n";
            pat += p.bytes;
        }
        const u64 area = swapStart - sigBEnd;   // the empty piece Your files gets at the first start
        if (l.files && l.files < kFilesMinBytes) fail("Your files needs at least " + gb(kFilesMinBytes) + ". Nothing was changed.");
        if (l.files > area - kFilesSlack) fail("Your files can be at most " + gb(area - kFilesSlack) + " here. Nothing was changed.");
        const u64 wants = area - kFilesSlack;
        if (l.files == 0) {
            out.mark += "files-min=" + num(wants) + "\n";
        } else {
            out.mark += "files-min=" + num(l.files) + "\nfiles-max=" + num(l.files) + "\n";
            if (wants > l.files) out.mark += "files-pad=" + num(wants - l.files) + "\n";
        }
        out.mark += placeLines;
        if (swapBytes > 0) out.mark += "swap=" + swapUuid + "\n";
        if (out.mark.size() > 1800) fail("The places’ names are too long to note down for the first start. Make them shorter. Nothing was changed.");
        for (const Gap &g : gaps(dd))
            if (g.start != room.start && g.size >= wants && g.size < area + MiB)
                fail("Another empty piece of this disk is almost as big as Your files’ room, so Zirah’s first start could put Your files there. "
                     "Change Your files’ size, or a place’s, by a few GB. Nothing was changed.");
        return out;
    };
    Disk after = d;
    after.parts.erase(std::remove_if(after.parts.begin(), after.parts.end(), [&](const Part &p) { return l.remove.count(p.number) > 0; }),
                      after.parts.end());
    if (shrinking)
        for (Part &p : after.parts) if (p.number == winNumber) p.size = l.shrinkTo;
    const Planned first = planOn(after);

    // Now the changes: Windows made smaller, the parts that go
    if (shrinking) shrinkWindowsTo(d, w, *winPart, l.shrinkTo);
    if (!l.remove.empty()) {
        if (inUse(d.path)) fail("Something on " + d.path + " came into use. Nothing more was changed.");
        progress("prepare", 6, 40, "Removing the parts you chose");
        std::vector<std::string> args{sf, "--no-reread", "--delete", d.path};
        for (int n : l.remove) args.push_back(std::to_string(n));
        const Result r = run(args);
        settle();
        readTable(d);
        for (int n : l.remove)
            if (byNumber(n)) fail("The parts you chose couldn’t all be removed (" + lastWords(r) + ").");
        run({px, "-u", d.path});
        settle();
    }
    for (Part &p : d.parts) probe(p);
    const Planned planned = planOn(d);
    bool same = planned.parts.size() == first.parts.size();
    for (size_t i = 0; same && i < planned.parts.size(); ++i)
        same = planned.parts[i].start == first.parts[i].start && planned.parts[i].size == first.parts[i].size;
    if (!same) fail("The disk didn’t come out as planned after the changes, so Zirah’s parts weren’t added. Start Install Zirah again to look at it.");
    const std::vector<NewPart> &plan = planned.parts;
    const std::string mark = planned.mark;

    // The new parts, all at once
    if (inUse(d.path)) fail("Something on " + d.path + " came into use. Nothing more was changed.");
    progress("prepare", 8, 70, "Making Zirah’s parts");
    std::string script;
    for (const NewPart &p : plan) {
        script += "start=" + num(p.start / d.sector) + ", size=" + num(p.size / d.sector) + ", type=" + p.type;
        if (!p.uuid.empty()) script += ", uuid=" + p.uuid;
        script += ", name=\"" + firstChars(p.name, 36) + "\"";   // GPT names hold 36 letters
        if (!p.attrs.empty()) script += ", attrs=\"" + p.attrs + "\"";
        script += "\n";
    }
    Result r = run({sf, "--no-reread", "--append", d.path}, script);
    if (r.status != 0) fail("Zirah’s parts couldn’t be added to the partition table (" + lastWords(r) + ").");
    run({px, "-a", d.path});
    settle();
    readTable(d);
    std::map<std::string, Part> made;
    std::vector<Part> placeParts;
    for (const NewPart &np : plan) {
        const Part *found = nullptr;
        for (const Part &p : d.parts) if (p.start == np.start) found = &p;
        if (!found || found->size != np.size || found->type != np.type) fail("Zirah’s parts aren’t in the partition table as written.");
        if (!exists("/sys/class/block/" + found->name)) run({px, "-a", "--nr", std::to_string(found->number), d.path});
        for (int i = 0; i < 40 && !exists(found->path); ++i) usleep(250 * 1000);
        if (!exists(found->path)) fail(found->path + " didn’t appear. Start the computer from the stick again, then try again.");
        if (np.role.rfind("place-", 0) == 0) placeParts.push_back(*found);
        else made[np.role] = *found;
        // Nothing old is found in a new part (copy A is written over whole)
        if (np.role != "usr" && np.role != "verity" && np.role != "sig") run({wipefs, "-a", "-q", found->path});
    }
    if (made.count("swap")) blankSwap(made["swap"].path);
    progress("prepare", 8, 100, "Zirah’s parts are made");

    // Copy A, block for block, then checked as Erase checks it
    const u64 copyBytes = src.usr.size + src.verity.size + src.sig.size;
    u64 copied = 0;
    progress("copy", 8, 0, "Copying Zirah " + src.version);
    int lastShown = -1;
    const std::vector<std::pair<Part, std::string>> copies{{src.usr, "usr"}, {src.verity, "verity"}, {src.sig, "sig"}};
    for (const std::pair<Part, std::string> &c : copies) {
        const Part &from = c.first;
        copyBlocks(from.path, made[c.second].path, from.size, [&](u64 doneHere) {
            const int sp = copyBytes ? int(std::min<u64>(99, (copied + doneHere) * 100 / copyBytes)) : 50;
            if (sp != lastShown) progress("copy", 8 + 64 * sp / 100, sp, "Copying Zirah " + src.version);
            lastShown = sp;
        });
        copied += from.size;
    }
    progress("copy", 72, 100, "Copied, with room for a spare copy");
    checkCopy(src, made["usr"], made["verity"], made["sig"], d.path, 72, 88);

    // Its start-up partition, and the shared places (Windows and Macs read them from today)
    progress("bootsetup", 88, 0, "Making the start-up part and the shared places");
    if (made.count("esp")) {
        r = run({mkvfat, "-F", "32", "-n", "ESP", made["esp"].path});
        if (r.status != 0) fail("Zirah’s start-up part couldn’t be made (" + lastWords(r) + ").");
    }
    if (made.count("xbootldr")) {
        r = run({mkvfat, "-F", "32", "-n", "ZIRAH-BOOT", made["xbootldr"].path});
        if (r.status != 0) fail("Zirah’s start-up part couldn’t be made (" + lastWords(r) + ").");
    }
    for (size_t i = 0; i < placeParts.size(); ++i) {
        if (l.places[i].kind != "shared") continue;
        r = run({mkexfat, "-L", firstChars(l.places[i].name, 11), placeParts[i].path});   // exFAT labels hold 11 letters
        if (r.status != 0) fail("The place “" + l.places[i].name + "” couldn’t be made (" + lastWords(r) + ").");
    }
    settle();

    const Part *esp = nullptr, *xb = made.count("xbootldr") ? &made["xbootldr"] : nullptr;
    if (made.count("esp")) esp = &made["esp"];
    else
        for (const Part &p : d.parts) if (p.path == espPath) esp = &p;
    if (!esp) fail("There’s no start-up partition on the disk.");
    StartExtras extra;
    extra.mark = mark;
    extra.windowsGone = windowsGoes;
    extra.others = others;
    setUpStart(d, src, *esp, xb, !made.count("esp"), code, 92, 99, extra);
    progress("done", 100, 100, "Zirah " + src.version + " is on " + (d.model.empty() ? d.path : d.model));
    emit("{\"ok\":true,\"version\":" + q(src.version) + ",\"disk\":" + q(d.path) + ",\"mok\":" + q(g_mok) + carriedJson() + "}");
    return 0;
}

int repair(const std::string &diskPath, const std::string &code)
{
    if (!code.empty() && !std::regex_match(code, std::regex("^[0-9]{6}$"))) fail("The one-time code must be 6 digits.");
    progress("prepare", 0, 0, "Looking at the disk");
    Disk d = checkTarget(diskPath);
    const ZirahOnDisk f = findZirah(d);
    if (f.slots.size() != 2) fail("Zirah wasn’t found on " + d.path + " (it has " + std::to_string(f.slots.size()) + " system copies, not 2).");
    for (const Slot &s : f.slots)
        if (s.verity.path.empty() || s.sig.path.empty()) fail("Zirah’s system partitions on " + d.path + " aren’t complete; use Start over.");
    need("sfdisk", "fdisk");
    need("bootctl", "systemd-boot");
    const Source src = findSource();
    const Slot &a = f.slots[0], &b = f.slots[1];
    if (src.usr.size > a.usr.size || src.verity.size > a.verity.size || src.sig.size > a.sig.size)
        fail("The stick’s system is bigger than Zirah’s place for it on this disk; use Start over.");
    // The first copy gets the stick's Zirah (its labels and UUIDs come last,
    // once it's all there); the spare is emptied for the next update. The
    // data partition is never touched.
    const std::string sf = need("sfdisk", "fdisk");
    auto relabel = [&](const Part &p, const std::string &label, const std::string &uuid) {
        Result r = run({sf, "--no-reread", "--part-label", d.path, std::to_string(p.number), label});
        if (r.status == 0 && !uuid.empty()) r = run({sf, "--no-reread", "--part-uuid", d.path, std::to_string(p.number), uuid});
        if (r.status != 0) fail("Partition " + p.path + " couldn’t be renamed: " + lastWords(r));
    };
    std::random_device rd;
    auto randomUuid = [&] {
        unsigned char u[16];
        for (auto &x : u) x = (unsigned char)(rd() & 0xFF);
        u[6] = (u[6] & 0x0F) | 0x40;
        u[8] = (u[8] & 0x3F) | 0x80;
        char s[40];
        std::snprintf(s, sizeof s, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
                      u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
        return std::string(s);
    };
    progress("prepare", 4, 50, "Setting the copies aside");
    for (const Part *p : {&a.usr, &a.verity, &a.sig, &b.usr, &b.verity, &b.sig}) relabel(*p, "_empty", randomUuid());
    // sfdisk tells the kernel, and udev looks at the partitions again: wait
    // until it's done, or opening them to write fails (found testing Repair
    // on 2 December 2026)
    run({need("partx", "util-linux"), "-u", d.path});
    settle();
    progress("prepare", 8, 100, "Ready to write Zirah " + src.version);
    const u64 total = src.usr.size + src.verity.size + src.sig.size;
    u64 base = 0;
    auto step = [&](u64 at) {
        const int sp = int(std::min<u64>(99, (base + at) * 100 / std::max<u64>(total, 1)));
        static int last = -1;
        if (sp != last) { last = sp; progress("copy", 8 + 64 * sp / 100, sp, "Writing Zirah " + src.version + " again"); }
    };
    copyBlocks(src.usr.path, a.usr.path, src.usr.size, step);
    base += src.usr.size;
    copyBlocks(src.verity.path, a.verity.path, src.verity.size, step);
    base += src.verity.size;
    copyBlocks(src.sig.path, a.sig.path, src.sig.size, step);
    relabel(a.usr, src.usr.label, src.usr.uuid);
    relabel(a.verity, src.verity.label, src.verity.uuid);
    relabel(a.sig, src.sig.label, src.sig.uuid);
    run({need("partx", "util-linux"), "-u", d.path});
    settle();
    readTable(d);
    progress("copy", 72, 100, "Written");
    checkCopy(src, a.usr, a.verity, a.sig, d.path, 72, 90);

    // The start files: only the stick's Zirah, so the ones that failed don't come back
    const Part *esp = nullptr, *xb = nullptr;
    for (const Part &p : d.parts) {
        if (p.type == kXbootldr) xb = &p;
        if (p.type != kEsp || esp) continue;
        const std::string dir = newDir("look-" + p.name);
        if (mountFs(p.path, dir, "vfat", true)) {
            if (!findPathCi(dir, {"EFI", "systemd"}).empty() || !findPathCi(dir, {"EFI", "Linux"}).empty()) esp = &p;
            unmount(dir);
        }
    }
    if (!esp)
        for (const Part &p : d.parts) if (p.type == kEsp) { esp = &p; break; }
    if (!esp) fail("There’s no start-up partition on the disk.");
    for (const Part *p : {esp, xb}) {
        if (!p) continue;
        const std::string dir = newDir("clean-" + p->name);
        if (!mountFs(p->path, dir, "vfat", false)) continue;
        const std::string linuxDir = findPathCi(dir, {"EFI", "Linux"});
        if (DIR *dd = linuxDir.empty() ? nullptr : opendir(linuxDir.c_str())) {
            static const std::regex name("^zirah_[0-9.]+(\\+[0-9]+(-[0-9]+)?)?\\.efi$", std::regex::icase);
            std::vector<std::string> gone;
            while (dirent *e = readdir(dd)) if (std::regex_match(e->d_name, name)) gone.push_back(linuxDir + "/" + e->d_name);
            closedir(dd);
            for (const std::string &g : gone) unlink(g.c_str());
        }
        unmount(dir);
    }
    bool besideWindows = false;
    {
        const std::string dir = newDir("win-" + esp->name);
        if (mountFs(esp->path, dir, "vfat", true)) {
            besideWindows = !findPathCi(dir, {"EFI", "Microsoft", "Boot", "bootmgfw.efi"}).empty();
            unmount(dir);
        }
    }
    setUpStart(d, src, *esp, xb, besideWindows, code, 90, 99);
    progress("done", 100, 100, "Zirah " + src.version + " written again; your files weren’t touched");
    emit("{\"ok\":true,\"version\":" + q(src.version) + ",\"disk\":" + q(d.path) + ",\"mok\":" + q(g_mok) + "}");
    return 0;
}

// ---- Repair: a person's files, copied to another drive ----

// A partition a person's files can go on (or be measured), in the helper's
// own mount namespace: read-only to look, writable to copy onto
bool mountForFiles(const Part &p, const std::string &dir, bool readOnly)
{
    if (p.fs == "ntfs") {
        if (readOnly) return mountNtfs(p.path, dir);
        if (mountFs(p.path, dir, "ntfs3", false)) return true;
        if (const std::string n3g = tool("ntfs-3g"); !n3g.empty()) {
            const Result r = run({n3g, "-o", "rw,noexec,nosuid,nodev", p.path, dir});
            if (r.status == 0) { g_mounts.push_back(dir); return true; }
        }
        return false;
    }
    std::string options;
    if (p.fs == "vfat") options = "utf8,shortname=mixed";
    else if (p.fs == "exfat") options = "iocharset=utf8";
    if (mountFs(p.path, dir, p.fs, readOnly, options)) return true;
    // Read-only, a journal that wasn't closed is left as it is (another
    // system's that wasn't shut down cleanly)
    if (readOnly && (p.fs == "ext4" || p.fs == "ext3")) return mountFs(p.path, dir, p.fs, true, "noload");
    if (readOnly && p.fs == "xfs") return mountFs(p.path, dir, p.fs, true, "norecovery");
    return false;
}

// The system a partition holds, from its os-release ("Ubuntu 22.04"): at
// the top, or in btrfs's usual subvolumes. Only plain files: a link could
// point anywhere on the stick.
std::string osName(const std::string &root)
{
    for (const char *rel : {"usr/lib/os-release", "etc/os-release", "@/usr/lib/os-release", "@/etc/os-release", "root/usr/lib/os-release",
                            "root/etc/os-release", "@rootfs/usr/lib/os-release"}) {
        const std::string path = root + "/" + rel;
        struct stat st{};
        if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        // Each folder on the way must be a folder, not a link
        bool plain = true;
        for (size_t s = path.find('/', root.size() + 1); s != std::string::npos; s = path.find('/', s + 1)) {
            struct stat ds{};
            if (lstat(path.substr(0, s).c_str(), &ds) != 0 || !S_ISDIR(ds.st_mode)) { plain = false; break; }
        }
        if (!plain) continue;
        const std::string text = readFile(path, 16384);
        std::map<std::string, std::string> v;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) nl = text.size();
            const std::string line = text.substr(pos, nl - pos);
            pos = nl + 1;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string val = trim(line.substr(eq + 1));
            if (val.size() >= 2 && (val[0] == '"' || val[0] == '\'') && val.back() == val[0]) val = val.substr(1, val.size() - 2);
            v[line.substr(0, eq)] = val;
        }
        std::string name = v["NAME"].empty() ? v["PRETTY_NAME"] : v["NAME"];
        if (name.empty()) continue;
        if (!v["VERSION_ID"].empty() && name.find(v["VERSION_ID"]) == std::string::npos) name += " " + v["VERSION_ID"];
        // Printable and short: it's shown as it is
        std::string out;
        for (unsigned char c : name) if (c >= 0x20 && c != 0x7f && c != '"' && c != '\\') out += char(c);
        return out.substr(0, 48);
    }
    return {};
}

// The encrypted data partition, opened with libcryptsetup (which systemd
// already brings, loaded only for this), read-only
struct Unlocked
{
    void *lib = nullptr, *cd = nullptr;
    std::string name;
} g_unlocked;
void lockAgain()
{
    if (!g_unlocked.lib) return;
    using Deactivate = int (*)(void *, const char *);
    using Free = void (*)(void *);
    auto deactivate = reinterpret_cast<Deactivate>(dlsym(g_unlocked.lib, "crypt_deactivate"));
    auto release = reinterpret_cast<Free>(dlsym(g_unlocked.lib, "crypt_free"));
    if (deactivate && g_unlocked.cd && !g_unlocked.name.empty())
        for (int i = 0; i < 20 && deactivate(g_unlocked.cd, g_unlocked.name.c_str()) == -EBUSY; ++i) usleep(250 * 1000);
    if (release && g_unlocked.cd) release(g_unlocked.cd);
    dlclose(g_unlocked.lib);
    g_unlocked = {};
}
void wipe(std::string &s)
{
    if (!s.empty()) explicit_bzero(s.data(), s.size());
    s.clear();
}

// What the person typed: the recovery key (as systemd makes it: 8 groups of
// 8 letters, joined by "-"; typed in any case, with spaces or without the
// dashes) or the start-up password, as typed. Tried, then wiped.
std::string unlockData(const Part &data, std::string &secret, bool readOnly = true)
{
    void *lib = dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { wipe(secret); fail("libcryptsetup isn’t on this system, so the encrypted files can’t be opened."); }
    using Init = int (*)(void **, const char *);
    using Load = int (*)(void *, const char *, void *);
    using Activate = int (*)(void *, const char *, int, const char *, size_t, uint32_t);
    auto init = reinterpret_cast<Init>(dlsym(lib, "crypt_init"));
    auto load = reinterpret_cast<Load>(dlsym(lib, "crypt_load"));
    auto activate = reinterpret_cast<Activate>(dlsym(lib, "crypt_activate_by_passphrase"));
    g_unlocked.lib = lib;
    void *cd = nullptr;
    if (!init || !load || !activate || init(&cd, data.path.c_str()) != 0) { wipe(secret); fail("The files’ partition " + data.path + " couldn’t be opened."); }
    g_unlocked.cd = cd;
    if (load(cd, nullptr, nullptr) != 0) { wipe(secret); fail("The files’ partition isn’t encrypted the way Zirah does it (no LUKS header)."); }
    std::vector<std::string> tries{secret};
    std::string k;
    for (char c : secret)
        if (!std::isspace((unsigned char)c) && c != '-') k += char(std::tolower((unsigned char)c));
    if (k.size() == 64 && k.find_first_not_of("cbdefghijklnrtuv") == std::string::npos) {
        std::string dashed;
        for (size_t i = 0; i < 64; i += 8) dashed += (i ? "-" : "") + k.substr(i, 8);
        if (dashed != secret) tries.push_back(dashed);
        wipe(dashed);
    }
    wipe(k);
    wipe(secret);
    const std::string name = "zirah-files-" + std::to_string(getpid());
    int r = -EPERM;
    for (std::string &t : tries) {
        if (r == -EPERM) r = activate(cd, name.c_str(), -1 /* any keyslot */, t.data(), t.size(), readOnly ? 1u /* read-only */ : 0u);
        wipe(t);
    }
    if (r == -EPERM) failKind("wrongkey", "That isn’t this disk’s recovery key or start-up password. Check it and try again; nothing was changed.");
    if (r == -EBUSY) failKind("busy", "Your files’ partition is already open on this computer. Close it (in Files), then try again.");
    if (r < 0) fail("Your files’ partition couldn’t be opened (" + std::string(std::strerror(-r)) + ").");
    g_unlocked.name = name;
    settle();
    return "/dev/mapper/" + name;
}

// Your files' file system (ext4; btrfs or XFS since "Choose my own"),
// mounted at DIR; its kind, or "" if it didn't mount. Read-only, a journal
// that wasn't closed is left as it is.
std::string mountData(const std::string &dev, const std::string &dir, bool readOnly)
{
    std::string fs;
    if (const std::string bl = tool("blkid"); !bl.empty()) fs = trim(run({bl, "-p", "-o", "value", "-s", "TYPE", dev}).out);
    if (fs != "btrfs" && fs != "xfs") fs = "ext4";
    if (mountFs(dev, dir, fs, readOnly)) return fs;
    if (readOnly && fs == "ext4" && mountFs(dev, dir, fs, true, "noload")) return fs;
    if (readOnly && fs == "xfs" && mountFs(dev, dir, fs, true, "norecovery")) return fs;
    return {};
}

struct CopyStats
{
    u64 total = 0, done = 0, files = 0, copied = 0, skipped = 0;
    std::vector<std::string> skippedNames;
    std::chrono::steady_clock::time_point lastTick{};
    uid_t owner = uid_t(-1);    // the files' owner on a drive that keeps owners (ext4 and the like)
};
// Folders that are only caches (~/.cache): left out
bool leaveOut(const std::string &name, int depth) { return depth == 1 && name == ".cache"; }

void sizeTree(const std::string &dir, CopyStats &st, int depth)
{
    if (depth > 64) return;
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    while (dirent *e = readdir(d)) {
        const std::string n = e->d_name;
        if (n == "." || n == ".." || leaveOut(n, depth)) continue;
        struct stat s{};
        if (lstat((dir + "/" + n).c_str(), &s) != 0) continue;
        if (S_ISDIR(s.st_mode)) sizeTree(dir + "/" + n, st, depth + 1);
        else if (S_ISREG(s.st_mode)) { st.total += u64(s.st_size); ++st.files; }
    }
    closedir(d);
}

void copyProgress(CopyStats &st, bool force = false)
{
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - st.lastTick < std::chrono::milliseconds(250)) return;
    st.lastTick = now;
    const int sp = st.total ? int(std::min<u64>(99, st.done * 100 / st.total)) : 99;
    progress("copy", 8 + 91 * sp / 100, sp, "Copying your files: " + gb(st.done) + " of " + gb(st.total));
}

void skip(CopyStats &st, const std::string &rel)
{
    ++st.skipped;
    if (st.skippedNames.size() < 5) st.skippedNames.push_back(rel);
}

void copyFile(const std::string &from, const std::string &to, const struct stat &s, CopyStats &st, const std::string &rel)
{
    const int in = open(from.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    const int out = in < 0 ? -1 : open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (in < 0 || out < 0) {
        if (in >= 0) close(in);
        skip(st, rel);
        st.done += u64(s.st_size);
        return;
    }
    std::vector<char> buf(MiB);
    bool ok = true;
    int err = 0;
    u64 at = 0;
    while (ok) {
        const ssize_t got = read(in, buf.data(), buf.size());
        if (got == 0) break;
        if (got < 0) { if (errno == EINTR) continue; ok = false; break; }
        size_t put = 0;
        while (put < size_t(got)) {
            const ssize_t w = write(out, buf.data() + put, size_t(got) - put);
            if (w <= 0) { if (w < 0 && errno == EINTR) continue; err = w < 0 ? errno : ENOSPC; ok = false; break; }
            put += size_t(w);
        }
        at += u64(got);
        st.done += u64(got);
        copyProgress(st);
    }
    if (ok) {
        const timespec times[2] = {s.st_atim, s.st_mtim};
        futimens(out, times);
        if (st.owner != uid_t(-1)) { int c = fchown(out, st.owner, st.owner); (void)c; }
    }
    if (close(out) != 0 && ok) { err = errno; ok = false; }
    close(in);
    if (!ok) {
        unlink(to.c_str());
        skip(st, rel);
        if (u64(s.st_size) > at) st.done += u64(s.st_size) - at;
        if (err == ENOSPC) failKind("space", "The drive is full. What was copied so far is on it.");
        return;
    }
    ++st.copied;
}

void copyTree(const std::string &from, const std::string &to, CopyStats &st, const std::string &rel, int depth)
{
    if (depth > 64) return;
    if (mkdir(to.c_str(), 0755) != 0 && errno != EEXIST) { skip(st, rel + "/"); return; }
    if (st.owner != uid_t(-1)) { int c = chown(to.c_str(), st.owner, st.owner); (void)c; }
    DIR *d = opendir(from.c_str());
    if (!d) { skip(st, rel + "/"); return; }
    std::vector<std::string> names;
    while (dirent *e = readdir(d)) {
        const std::string n = e->d_name;
        if (n != "." && n != ".." && !leaveOut(n, depth)) names.push_back(n);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        struct stat s{};
        const std::string f = from + "/" + n, t = to + "/" + n, r = rel + "/" + n;
        if (lstat(f.c_str(), &s) != 0) continue;
        if (S_ISDIR(s.st_mode)) copyTree(f, t, st, r, depth + 1);
        else if (S_ISREG(s.st_mode)) copyFile(f, t, s, st, r);
        // links, sockets and the like aren't a person's files
    }
}

int copyFiles(const std::string &diskPath, const std::string &targetPath)
{
    // The key first, so it's out of the pipe; wiped once tried, or on the
    // way out whatever happens next
    std::string secret;
    struct Wiper { std::string &s; ~Wiper() { wipe(s); } } wiper{secret};
    {
        char buf[4096];
        ssize_t n;
        while (secret.size() < 4096 && (n = read(STDIN_FILENO, buf, sizeof buf)) > 0) secret.append(buf, size_t(n));
        explicit_bzero(buf, sizeof buf);
        while (!secret.empty() && (secret.back() == '\n' || secret.back() == '\r')) secret.pop_back();
    }
    static const std::regex shape("^/dev/[A-Za-z0-9]+$");
    if (!std::regex_match(diskPath, shape) || !std::regex_match(targetPath, shape)) { wipe(secret); fail("That isn’t a disk’s or a drive’s name."); }
    progress("unlock", 0, 0, "Looking at the disks");
    Disk d = findDisk(diskPath);
    const std::set<std::string> boot = bootDisks();
    if (boot.count(d.path)) { wipe(secret); fail("Zirah runs from " + d.path + "; its files are the ones in use here."); }
    for (Part &p : d.parts) probe(p);
    const ZirahOnDisk f = findZirah(d);
    if (!f.hasData) { wipe(secret); fail("There are no files to copy on " + (d.model.empty() ? d.path : d.model) + ": Zirah’s data partition isn’t there (it’s made at the first start)."); }
    Part data = f.data;
    probe(data);

    // The drive to copy to: a partition of another disk, not the one Zirah runs from
    std::set<std::string> under;
    wholeDisks("/sys/class/block/" + sysName(targetPath), under);
    if (!exists("/sys/class/block/" + sysName(targetPath) + "/partition") || under.size() != 1) { wipe(secret); fail(targetPath + " isn’t a partition of a drive."); }
    const std::string targetDisk = *under.begin();
    if (targetDisk == d.path) { wipe(secret); fail("That drive is the one the files are on. Choose another drive."); }
    if (boot.count(targetDisk)) { wipe(secret); fail("Zirah runs from that drive. Choose another one."); }
    Part target;
    target.path = targetPath;
    target.name = sysName(targetPath);
    probe(target);
    if (!canHoldFiles(target.fs)) { wipe(secret); fail("That drive’s format (" + (target.fs.empty() ? std::string("none") : target.fs) + ") can’t take files here. Use a drive formatted as exFAT, FAT32, NTFS or ext4."); }
    if (readFile("/sys/class/block/" + sysName(targetDisk) + "/ro", 8).rfind("1", 0) == 0) { wipe(secret); fail("That drive is read-only."); }

    // Open the files, read-only all the way down
    std::string dev = data.path;
    if (data.fs == "crypto_LUKS") {
        progress("unlock", 2, 20, "Opening your files with the key");
        dev = unlockData(data, secret);
    } else {
        wipe(secret);
    }
    progress("unlock", 5, 100, "Opened, read-only");
    const std::string from = newDir("files");
    if (mountData(dev, from, true).empty()) fail("Your files couldn’t be read (the partition didn’t mount, even read-only).");
    const std::string home = from + "/home";
    std::vector<std::string> people;
    if (DIR *dd = opendir(home.c_str())) {
        while (dirent *e = readdir(dd)) {
            const std::string n = e->d_name;
            if (n != "." && n != ".." && n != "lost+found" && isDir(home + "/" + n)) people.push_back(n);
        }
        closedir(dd);
    }
    std::sort(people.begin(), people.end());
    if (people.empty()) fail("There’s no one’s home folder on that disk, so there’s nothing to copy.");

    progress("measure", 6, 0, "Adding up what to copy");
    CopyStats st;
    for (const std::string &p : people) sizeTree(home + "/" + p, st, 1);
    const std::string to = newDir("drive");
    if (!mountForFiles(target, to, false)) fail("The drive " + targetPath + " couldn’t be opened to write on.");
    struct statvfs sv{};
    if (statvfs(to.c_str(), &sv) != 0) fail("The drive’s free space couldn’t be read.");
    const u64 room = u64(sv.f_bavail) * sv.f_frsize;
    if (room < st.total + 64 * MiB)
        failKind("space", "Your files take " + gb(st.total) + "; the drive has " + gb(room) + " free. Use a bigger drive, or make room on it.");
    // Owners only where the drive keeps them: the person who asked
    if (target.fs == "ext4" || target.fs == "ext3" || target.fs == "ext2" || target.fs == "btrfs" || target.fs == "xfs")
        if (const char *uid = std::getenv("PKEXEC_UID")) st.owner = uid_t(std::strtoul(uid, nullptr, 10));
    progress("measure", 8, 100, std::to_string(st.files) + " files, " + gb(st.total));

    // A new folder of their own: "Zirah files 2026-12-03", or "… (2)"
    char date[32];
    const time_t now = time(nullptr);
    tm local{};
    localtime_r(&now, &local);
    std::strftime(date, sizeof date, "%Y-%m-%d", &local);
    std::string folder = std::string("Zirah files ") + date;
    for (int i = 2; exists(to + "/" + folder) && i < 100; ++i) folder = std::string("Zirah files ") + date + " (" + std::to_string(i) + ")";
    if (mkdir((to + "/" + folder).c_str(), 0755) != 0) fail("A folder couldn’t be made on the drive (" + std::string(std::strerror(errno)) + ").");
    if (st.owner != uid_t(-1)) { int c = chown((to + "/" + folder).c_str(), st.owner, st.owner); (void)c; }
    copyProgress(st, true);
    for (const std::string &p : people) copyTree(home + "/" + p, to + "/" + folder + "/" + p, st, p, 1);
    progress("copy", 99, 100, "Writing it all out to the drive");
    sync();
    unmount(to);
    unmount(from);
    lockAgain();
    progress("done", 100, 100, "Copied " + std::to_string(st.copied) + " files, " + gb(st.total));
    std::string skipped = "[";
    for (size_t i = 0; i < st.skippedNames.size(); ++i) skipped += std::string(i ? "," : "") + q(st.skippedNames[i]);
    emit("{\"ok\":true,\"files\":" + num(st.copied) + ",\"bytes\":" + num(st.total) + ",\"skipped\":" + num(st.skipped) +
         ",\"skippedNames\":" + skipped + "],\"folder\":" + q(folder) + ",\"people\":" + num(people.size()) + "}");
    return 0;
}

// ---- Make Your files smaller ----

// The key from standard input (wiped by the caller's Wiper)
std::string readSecret()
{
    std::string secret;
    char buf[4096];
    ssize_t n;
    while (secret.size() < 4096 && (n = read(STDIN_FILENO, buf, sizeof buf)) > 0) secret.append(buf, size_t(n));
    explicit_bzero(buf, sizeof buf);
    while (!secret.empty() && (secret.back() == '\n' || secret.back() == '\r')) secret.pop_back();
    return secret;
}

// Where the files begin inside the encrypted partition, and whether its
// encryption follows the partition's size (LUKS2 "dynamic"): only then can
// the partition get smaller under it
struct LuksFacts { u64 offset = 0; bool dynamic = false; };
LuksFacts luksFacts(const Part &data)
{
    LuksFacts lf;
    void *lib = dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
    if (!lib) fail("libcryptsetup isn’t on this system, so the encrypted files can’t be opened.");
    using Init = int (*)(void **, const char *);
    using Load = int (*)(void *, const char *, void *);
    using Offset = uint64_t (*)(void *);
    using DumpJson = int (*)(void *, const char **, uint32_t);
    using Free = void (*)(void *);
    auto init = reinterpret_cast<Init>(dlsym(lib, "crypt_init"));
    auto load = reinterpret_cast<Load>(dlsym(lib, "crypt_load"));
    auto offset = reinterpret_cast<Offset>(dlsym(lib, "crypt_get_data_offset"));
    auto dump = reinterpret_cast<DumpJson>(dlsym(lib, "crypt_dump_json"));
    auto release = reinterpret_cast<Free>(dlsym(lib, "crypt_free"));
    void *cd = nullptr;
    if (init && load && offset && init(&cd, data.path.c_str()) == 0 && load(cd, nullptr, nullptr) == 0) {
        lf.offset = offset(cd) * 512;
        const char *json = nullptr;
        if (dump && dump(cd, &json, 0) == 0 && json) {
            const J segs = parseJson(json)["segments"];
            for (const auto &kv : segs.o)
                if (kv.second["size"].str() == "dynamic") lf.dynamic = true;
        }
    }
    if (cd && release) release(cd);
    dlclose(lib);
    return lf;
}

// Your files on DISK, with checks: the disk isn't the one running, Zirah's
// files partition is there, and its encryption can follow a smaller partition
struct FilesHere { Disk disk; Part data; LuksFacts luks; bool encrypted = false; };
FilesHere filesOn(const std::string &diskPath)
{
    static const std::regex shape("^/dev/[A-Za-z0-9]+$");
    if (!std::regex_match(diskPath, shape)) fail("That isn’t a disk’s name.");
    FilesHere h;
    h.disk = findDisk(diskPath);
    if (bootDisks().count(h.disk.path)) fail("Zirah runs from " + h.disk.path + "; Your files can only get smaller from the Zirah USB stick.");
    for (Part &p : h.disk.parts) probe(p);
    const ZirahOnDisk f = findZirah(h.disk);
    if (!f.hasData) fail("There’s no Your files partition on " + (h.disk.model.empty() ? h.disk.path : h.disk.model) + ".");
    h.data = f.data;
    probe(h.data);
    h.encrypted = h.data.fs == "crypto_LUKS";
    if (h.encrypted) {
        h.luks = luksFacts(h.data);
        if (!h.luks.dynamic) fail("Your files’ encryption has a fixed size, so its partition can’t get smaller.");
    } else if (h.data.fs == "xfs") {
        failKind("xfs", "Your files is XFS, which can’t be made smaller.");
    } else if (h.data.fs != "ext4" && h.data.fs != "btrfs") {
        fail("Your files’ partition isn’t ext4 or btrfs (" + (h.data.fs.empty() ? std::string("nothing found") : h.data.fs) + "), so it can’t get smaller here.");
    }
    return h;
}
// ...and once it's open: XFS can only grow
void canShrinkKind(const std::string &fs)
{
    if (fs == "xfs") failKind("xfs", "Your files is XFS, which can’t be made smaller. Disks can still grow it.");
}
// How small: what's used (the file system's own estimate, from resize2fs -P),
// room to breathe (10% of it, at least 4 GiB), and the encryption's header
struct Room { u64 size = 0, used = 0, min = 0, max = 0, block = 4096; uid_t owner = 0; std::vector<std::string> names; };
Room measureFiles(const FilesHere &h, const std::string &dev, const std::string &mounted)
{
    Room r;
    r.size = h.data.size;
    struct statvfs sv{};
    if (statvfs(mounted.c_str(), &sv) != 0) fail("Your files’ free space couldn’t be read.");
    r.block = sv.f_frsize ? sv.f_frsize : 4096;
    r.used = u64(sv.f_blocks - sv.f_bfree) * r.block;
    // Whose they are: the first home folder's owner gets the new place
    const std::string home = mounted + "/home";
    std::vector<std::string> people;
    if (DIR *dd = opendir(home.c_str())) {
        while (dirent *e = readdir(dd)) {
            const std::string n = e->d_name;
            if (n != "." && n != ".." && n != "lost+found" && isDir(home + "/" + n)) people.push_back(n);
        }
        closedir(dd);
    }
    std::sort(people.begin(), people.end());
    struct stat st{};
    if (!people.empty() && stat((home + "/" + people[0]).c_str(), &st) == 0) r.owner = st.st_uid;
    // Its places, so the new one's name isn't taken
    const J places = parseJson(readFile(mounted + "/var/lib/zirah/disk/places.json", 1 << 20));
    for (const J &p : places["places"].a) r.names.push_back(p["name"].str());
    std::set<std::string> here;
    for (const Part &p : h.disk.parts) here.insert(p.uuid);
    const J pending = parseJson(readFile(mounted + "/var/lib/zirah/disk/pending.json", 1 << 16));
    for (const J &p : pending["pending"].a)
        if (here.count(lower(p["uuid"].str()))) r.names.push_back(p["name"].str());
    (void)dev;
    return r;
}
void finishRoom(Room &r, const FilesHere &h, const std::string &dev, const std::string &fs)
{
    u64 estimate = r.used;
    if (fs == "ext4") {
        const Result p = run({need("resize2fs", "e2fsprogs"), "-P", dev});
        std::smatch m;
        if (std::regex_search(p.out, m, std::regex("minimum size of the filesystem: ([0-9]+)")))
            estimate = std::max(estimate, u64(std::strtoull(m[1].str().c_str(), nullptr, 10)) * r.block);
    }
    const u64 breathe = std::max<u64>(4 * GiB, r.used / 10);
    r.min = ((estimate + breathe + h.luks.offset + GiB - 1) / GiB) * GiB;
    r.max = h.data.size > GiB ? ((h.data.size - GiB) / MiB) * MiB : 0;
}
std::string roomJson(const Room &r)
{
    std::string names = "[";
    for (size_t i = 0; i < r.names.size(); ++i) names += (i ? "," : "") + q(r.names[i]);
    return "\"size\":" + num(r.size) + ",\"used\":" + num(r.used) + ",\"min\":" + num(r.min) + ",\"max\":" + num(r.max) + ",\"names\":" + names + "]";
}

int filesRoom(const std::string &diskPath)
{
    std::string secret = readSecret();
    struct Wiper { std::string &s; ~Wiper() { wipe(s); } } wiper{secret};
    progress("unlock", 0, 0, "Looking at the disk");
    const FilesHere h = filesOn(diskPath);
    std::string dev = h.data.path;
    if (h.encrypted) {
        progress("unlock", 20, 20, "Opening your files with the key");
        dev = unlockData(h.data, secret);
    } else {
        wipe(secret);
    }
    const std::string dir = newDir("files");
    const std::string fs = mountData(dev, dir, true);
    if (fs.empty()) fail("Your files couldn’t be read (the partition didn’t mount, even read-only).");
    canShrinkKind(fs);
    Room r = measureFiles(h, dev, dir);
    unmount(dir);
    finishRoom(r, h, dev, fs);
    lockAgain();
    progress("done", 100, 100, "Measured");
    emit("{\"ok\":true," + roomJson(r) + "}");
    return 0;
}

int shrinkFiles(const std::string &diskPath, const std::string &bytesArg, const std::string &kind, const std::string &nameArg)
{
    std::string secret = readSecret();
    struct Wiper { std::string &s; ~Wiper() { wipe(s); } } wiper{secret};
    if (kind != "zirah" && kind != "shared") { wipe(secret); fail("The new place is “zirah” (encrypted) or “shared” (exFAT)."); }
    // Its name: shown in Files, and its folder there
    const std::string name = trim(nameArg);
    if (name.empty() || name.size() > 64 || name[0] == '.') { wipe(secret); fail("Give the new place a name of up to 40 letters, not starting with a dot."); }
    for (unsigned char c : name)
        if (c < 0x20 || c == '/' || c == '"' || c == '\\' || c == 0x7F) { wipe(secret); fail("A name can’t have / \\ or \" in it."); }
    if (!std::regex_match(bytesArg, std::regex("^[0-9]{1,16}$"))) { wipe(secret); fail("A size must be a number of bytes."); }
    const u64 bytes = std::strtoull(bytesArg.c_str(), nullptr, 10) / MiB * MiB;

    progress("unlock", 0, 0, "Looking at the disk");
    FilesHere h = filesOn(diskPath);
    const u64 newEnd = h.data.start + bytes, oldEnd = h.data.start + h.data.size;
    if (bytes >= h.data.size || oldEnd - newEnd < GiB) { wipe(secret); fail("That doesn’t free at least 1 GB."); }
    std::string dev = h.data.path;
    if (h.encrypted) {
        progress("unlock", 4, 30, "Opening your files with the key");
        dev = unlockData(h.data, secret, false);
    } else {
        wipe(secret);
    }

    std::string fs;
    if (const std::string bl = tool("blkid"); !bl.empty()) fs = trim(run({bl, "-p", "-o", "value", "-s", "TYPE", dev}).out);
    if (fs != "btrfs" && fs != "xfs") fs = "ext4";
    canShrinkKind(fs);
    // Checked first, as resize2fs wants (btrfs checks itself as it moves its files)
    if (fs == "ext4") {
        progress("check", 8, 0, "Checking Your files");
        const Result fsck = run({need("e2fsck", "e2fsprogs"), "-f", "-y", dev}, {}, {}, [] { progress("check", 10, 50, "Checking Your files"); });
        if (fsck.status < 0 || fsck.status >= 4) fail("Checking Your files found something it couldn’t fix (" + lastWords(fsck) + "). Nothing was changed.");
    }

    // How small it may be, and whose it is; refused before anything is written
    const std::string dir = newDir("files");
    if (mountData(dev, dir, true).empty()) fail("Your files couldn’t be opened after the check.");
    Room r = measureFiles(h, dev, dir);
    unmount(dir);
    // (a note of an earlier try whose partition never came is no one's)
    std::set<std::string> here;
    for (const Part &p : h.disk.parts) here.insert(p.uuid);
    for (const std::string &n : r.names)
        if (lower(n) == lower(name)) fail("There’s already a place called “" + name + "”.");
    finishRoom(r, h, dev, fs);
    if (bytes < r.min) fail("Your files needs at least " + gb(r.min) + ": what’s in it, and room to breathe.");

    // The note for the next start, with the new partition's ID, chosen here so the note can name it
    if (mountData(dev, dir, false).empty()) fail("Your files couldn’t be opened to write a note in them.");
    unsigned char raw[16];
    if (getrandom(raw, sizeof raw, 0) != sizeof raw) { unmount(dir); fail("No random numbers for the new part’s ID."); }
    raw[6] = (raw[6] & 0x0F) | 0x40;
    raw[8] = (raw[8] & 0x3F) | 0x80;
    char uuid[40];
    std::snprintf(uuid, sizeof uuid, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", raw[0], raw[1], raw[2], raw[3], raw[4], raw[5],
                  raw[6], raw[7], raw[8], raw[9], raw[10], raw[11], raw[12], raw[13], raw[14], raw[15]);
    {
        const std::string diskDir = dir + "/var/lib/zirah/disk";
        mkdir((dir + "/var/lib/zirah").c_str(), 0755);
        mkdir(diskDir.c_str(), 0700);
        const J old = parseJson(readFile(diskDir + "/pending.json", 1 << 16));
        std::string list;
        for (const J &p : old["pending"].a)
            if (here.count(lower(p["uuid"].str())))
                list += "{\"uuid\":" + q(p["uuid"].str()) + ",\"name\":" + q(p["name"].str()) + ",\"kind\":" + q(p["kind"].str()) +
                    ",\"owner\":" + num(u64(p["owner"].num())) + "},";
        list += "{\"uuid\":" + q(uuid) + ",\"name\":" + q(name) + ",\"kind\":" + q(kind) + ",\"owner\":" + num(r.owner) + "}";
        if (!writeText(diskDir + "/pending.json", "{\"pending\":[" + list + "]}\n")) { unmount(dir); fail("The note for the next start couldn’t be written."); }
        chmod((diskDir + "/pending.json").c_str(), 0600);
    }
    unmount(dir);

    // The file system first, to fit inside the smaller partition (after the encryption's header)
    progress("shrink", 15, 0, "Making Your files smaller: moving files from its end");
    const u64 fsKiB = (bytes - h.luks.offset) / 1024 / 4 * 4;
    auto started = std::chrono::steady_clock::now();
    auto shrinkTick = [&] {
        const int secs = int(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count());
        progress("shrink", 15 + std::min(60, secs / 10), std::min(95, secs / 6), "Making Your files smaller: moving files from its end");
    };
    if (fs == "btrfs") {
        // btrfs gets smaller while it's open: the kernel moves its files (BTRFS_IOC_RESIZE),
        // in a child, so the progress lines keep coming
        if (mountData(dev, dir, false).empty()) fail("Your files couldn’t be opened to make it smaller.");
        const pid_t pid = fork();
        if (pid == 0) {
            const int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            btrfs_ioctl_vol_args args{};
            std::snprintf(args.name, sizeof args.name, "1:%llu", (unsigned long long)fsKiB * 1024);
            _exit(fd >= 0 && ioctl(fd, BTRFS_IOC_RESIZE, &args) == 0 ? 0 : (errno & 0x7f) ? (errno & 0x7f) : 1);
        }
        int status = 0;
        while (pid > 0 && waitpid(pid, &status, WNOHANG) == 0) {
            usleep(330 * 1000);
            shrinkTick();
        }
        unmount(dir);
        const int why = pid > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        if (why != 0)
            fail(std::string("Your files couldn’t be made that small (") + (why > 0 ? std::strerror(why) : "it stopped") +
                 "). Its partition wasn’t changed; Zirah grows it back at its next start.");
    } else {
        const Result rs = run({need("resize2fs", "e2fsprogs"), dev, std::to_string(fsKiB) + "K"}, {}, {}, shrinkTick);
        if (rs.status != 0) fail("Your files couldn’t be made that small (" + lastWords(rs) + "). Its partition wasn’t changed; Zirah grows it back at its next start.");
    }
    sync();
    lockAgain();

    // Then the partition, and the freed space's own
    progress("table", 80, 0, "Making its partition smaller");
    const u64 sector = h.disk.sector ? h.disk.sector : 512;
    const std::string sf = need("sfdisk", "fdisk");
    Result t = run({sf, "--no-reread", "--no-tell-kernel", "-N", std::to_string(h.data.number), h.disk.path}, "," + num(bytes / sector) + "\n");
    if (t.status != 0) fail("Its partition couldn’t be made smaller (" + lastWords(t) + "). Zirah grows Your files back at its next start.");
    progress("table", 88, 50, "Keeping the freed space for the new place");
    const std::string type = kind == "zirah" ? "0FC63DAF-8483-4772-8E79-3D69D8477DE4" : "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7";
    t = run({sf, "--no-reread", "--no-tell-kernel", "--append", h.disk.path},
            "start=" + num(newEnd / sector) + ", size=" + num((oldEnd - newEnd) / sector) + ", type=" + type + ", uuid=" + uuid + ", name=\"" + name + "\"\n");
    if (t.status != 0) fail("The freed space couldn’t get a partition of its own (" + lastWords(t) + "). Zirah grows Your files back at its next start.");
    run({need("partx", "util-linux"), "-u", h.disk.path});
    settle();
    // Read back
    Disk after = findDisk(h.disk.path);
    bool shrunk = false, made = false;
    for (const Part &p : after.parts) {
        if (p.uuid == h.data.uuid && p.size == bytes) shrunk = true;
        if (p.uuid == uuid && p.start == newEnd) made = true;
    }
    if (!shrunk || !made) fail("The partition table doesn’t read back as written. Start Zirah: it checks its disk itself.");
    progress("done", 100, 100, "Your files is " + gb(bytes) + "; “" + name + "” is made at the next start");
    emit("{\"ok\":true,\"size\":" + num(bytes) + ",\"freed\":" + num(oldEnd - newEnd) + ",\"name\":" + q(name) + "}");
    return 0;
}
}   // namespace


int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    signal(SIGHUP, SIG_IGN);    // the window may close; installing goes on
    std::vector<std::string> a(argv + 1, argv + argc);
    if (geteuid() != 0) {
        emit("{\"error\":" + q("This helper runs only through pkexec.") + "}");
        return 2;
    }
    if (a.size() >= 2 && a[0] == "--min-bytes") {
        if (std::getenv("PKEXEC_UID") || !std::regex_match(a[1], std::regex("^[0-9]{1,16}$"))) {
            emit("{\"error\":" + q("--min-bytes is for tests by root, not through pkexec.") + "}");
            return 2;
        }
        g_minBytes = std::strtoull(a[1].c_str(), nullptr, 10);
        a.erase(a.begin(), a.begin() + 2);
    }
    if (a.size() >= 2 && a[0] == "--source") {
        if (std::getenv("PKEXEC_UID")) {
            emit("{\"error\":" + q("--source is for tests by root, not through pkexec.") + "}");
            return 2;
        }
        g_test = true;
        g_testSource = a[1];
        a.erase(a.begin(), a.begin() + 2);
        if (a.size() >= 2 && a[0] == "--pretend-windows") {
            g_pretendWindows = a[1];
            a.erase(a.begin(), a.begin() + 2);
        }
    }
    umask(022);
    int code = 2;
    try {
        privateMounts();
        if (a.size() == 1 && a[0] == "list-disks") { emit(disksJson()); code = 0; }
        else if (a.size() == 1 && a[0] == "check") {
            // (one line: JSON's own line breaks and tabs are only spaces between its parts)
            std::string r = trim(keptCheck());
            std::replace(r.begin(), r.end(), '\n', ' ');
            std::replace(r.begin(), r.end(), '\t', ' ');
            emit("{\"check\":" + (r.empty() ? std::string("null") : r) + "}");
            code = 0;
        }
        else if (!a.empty() && a[0] == "install" && (a.size() == 5 || (a.size() == 6 && a[5] == "carry"))) {
            readInput();   // swap=, the parts ("own") and the carry lines
            if (a.size() == 6) readCarry();
            prepareCheck();
            code = a[2] == "own" ? installOwn(a[1], a[4]) : install(a[1], a[2], a[3], a[4]);
        }
        else if ((a.size() == 2 || a.size() == 3) && a[0] == "repair") code = repair(a[1], a.size() == 3 ? a[2] : "");
        else if (a.size() == 3 && a[0] == "copy-files") code = copyFiles(a[1], a[2]);
        else if (a.size() == 2 && a[0] == "files-room") code = filesRoom(a[1]);
        else if (a.size() == 5 && a[0] == "shrink-files") code = shrinkFiles(a[1], a[2], a[3], a[4]);
        else {
            emit("{\"error\":" + q("usage: zirah-install-helper list-disks | check | install DISK erase|beside|own BYTES MOKCODE [carry] | repair DISK [MOKCODE] | copy-files DISK PARTITION | files-room DISK | shrink-files DISK BYTES zirah|shared NAME") + "}");
            code = 2;
        }
    } catch (const Failure &f) {
        emit("{\"error\":" + q(f.why) + (f.kind.empty() ? "" : ",\"kind\":" + q(f.kind)) + ",\"pct\":" +
             std::to_string(std::max(g_lastPct, 0)) + "}");
        code = 3;
    }
    cleanUp();
    lockAgain();
    return code;
}
