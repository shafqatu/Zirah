// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-travel-sweep: root's part of travel mode (../CONTRACT.md). The packed
// files' own blocks were written over before they were removed; this is for
// what older saves, moves and deleted copies of them left in the empty space.
//
//   1. the empty space is written over through files without a name: whatever
//      stops this, the kernel gives the room back. A piece stays free all the
//      while so that the computer keeps running (a gigabyte or a hundredth);
//      its turn comes last, swapped against a piece that's done (see rest())
//   2. the file system's journal is written out and wiped: it can hold names
//   3. the disk is told which blocks are empty (TRIM; a disk that doesn't know
//      it says so). An encrypted disk passes that on only while this runs:
//      with it on, somebody with the disk could see how full it is, so it's
//      off again right after
//
// It takes nothing from whoever starts it: no arguments, no input. Progress for
// everyone to read, in /run/zirah/travel-sweep.json:
//   {"done":…,"total":…,"finished":false,"ssd":true,"trimmed":true,"journal":true,"left":…}
// Meanwhile the disk looks nearly full: src/common/travelsweep.h tells whoever
// would make room or warn that it isn't
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>
#include <linux/ext4.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace
{
constexpr const char *kState = "/run/zirah/travel-sweep.json";
constexpr const char *kKey = "/var/lib/zirah/disk/management.key";
constexpr uint32_t kAllowDiscards = 1u << 3, kRefresh = 1u << 18, kSuspended = 1u << 21;

volatile sig_atomic_t g_stop = 0;
void onStop(int) { g_stop = 1; }

struct State
{
    unsigned long long done = 0, total = 0, left = 0;
    bool finished = false, ssd = false, trimmed = false, journal = false;
    void write() const
    {
        char text[400];
        const auto b = [](bool v) { return v ? "true" : "false"; };
        const int n = snprintf(text, sizeof text, "{\"done\":%llu,\"total\":%llu,\"left\":%llu,\"finished\":%s,\"ssd\":%s,\"trimmed\":%s,\"journal\":%s}\n", done, total, left, b(finished),
                               b(ssd), b(trimmed), b(journal));
        const std::string next = std::string(kState) + ".new";
        // 0755 whatever this program's umask (077): when the sweep is the first to make it, the
        // shell, Control Panel and Files must still read in it (disk.json, disk-health.json, this note)
        if (::mkdir("/run/zirah", 0755) == 0) (void)::chmod("/run/zirah", 0755);
        const int fd = ::open(next.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd < 0) return;
        (void)::fchmod(fd, 0644);
        const bool ok = ::write(fd, text, size_t(n)) == n;
        ::close(fd);
        if (ok) ::rename(next.c_str(), kState);
    }
};

/** Touches the note every few seconds for as long as this program lives (src/common/travelsweep.h). */
void sayAlive()
{
    sigset_t all, before;
    ::sigfillset(&all);
    ::pthread_sigmask(SIG_BLOCK, &all, &before);      // (signals are for the one that writes)
    try {
        std::thread([] {
            for (;;) {
                ::sleep(5);
                (void)::utimensat(AT_FDCWD, kState, nullptr, AT_SYMLINK_NOFOLLOW);
            }
        }).detach();
    } catch (const std::exception &e) {
        std::fprintf(stderr, "zirah-travel-sweep: %s\n", e.what());
    }
    ::pthread_sigmask(SIG_SETMASK, &before, nullptr);
}

std::string readSmall(const std::string &path)
{
    char b[256];
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    const ssize_t n = fd >= 0 ? ::read(fd, b, sizeof b) : -1;
    if (fd >= 0) ::close(fd);
    std::string s(b, n > 0 ? size_t(n) : 0);
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

/** Free for people now (the file system keeps a share for the system beside it). */
bool freeNow(int fd, unsigned long long *forPeople, unsigned long long *all)
{
    struct statvfs v;
    if (::fstatvfs(fd, &v) != 0) return false;
    *forPeople = (unsigned long long)v.f_bavail * v.f_frsize;
    *all = (unsigned long long)v.f_blocks * v.f_frsize;
    return true;
}

// ---- TRIM through the encrypted disk -------------------------------------------------------------

/** The name of the encrypted disk the file system is on ("root"), or "" when it isn't on one. */
std::string mapping(dev_t dev)
{
    const std::string at = "/sys/dev/block/" + std::to_string(major(dev)) + ":" + std::to_string(minor(dev)) + "/dm/";
    return readSmall(at + "uuid").rfind("CRYPT-LUKS2-", 0) == 0 ? readSmall(at + "name") : std::string();
}

/**
 * Lets empty-block notices through the encrypted disk, or stops them again: its
 * table is loaded anew with or without that one option (as "cryptsetup refresh"
 * does, in one step of the kernel's). `was`: its options before.
 */
bool discards(const std::string &name, bool allow, uint32_t *was)
{
    struct Active { uint64_t offset, ivOffset, size; uint32_t flags; };
    struct stat st = {};
    if (::lstat(kKey, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0 || (st.st_mode & 077) != 0) return false;
    std::string key = readSmall(kKey);
    while (!key.empty() && (key.back() == '\n' || key.back() == '\r')) key.pop_back();
    if (key.size() < 32) return false;
    void *lib = ::dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { ::explicit_bzero(key.data(), key.size()); return false; }
    const auto init = reinterpret_cast<int (*)(void **, const char *)>(::dlsym(lib, "crypt_init_by_name"));
    const auto active = reinterpret_cast<int (*)(void *, const char *, Active *)>(::dlsym(lib, "crypt_get_active_device"));
    const auto activate = reinterpret_cast<int (*)(void *, const char *, int, const char *, size_t, uint32_t)>(::dlsym(lib, "crypt_activate_by_passphrase"));
    const auto release = reinterpret_cast<void (*)(void *)>(::dlsym(lib, "crypt_free"));
    const auto setLog = reinterpret_cast<void (*)(void *, void (*)(int, const char *, void *), void *)>(::dlsym(lib, "crypt_set_log_callback"));
    if (setLog) setLog(nullptr, [](int level, const char *text, void *) { if (level == 1) std::fputs(text, stderr); }, nullptr);
    bool ok = false;
    void *cd = nullptr;
    if (init && active && activate && release && init(&cd, name.c_str()) == 0) {
        Active now = {};
        if (active(cd, name.c_str(), &now) == 0 && !(now.flags & kSuspended)) {
            if (was && allow) *was = now.flags;
            const uint32_t flags = allow ? (now.flags | kAllowDiscards) : (was ? *was : now.flags & ~kAllowDiscards);
            if ((now.flags & kAllowDiscards) == (flags & kAllowDiscards)) ok = true;
            else {
                const int r = activate(cd, name.c_str(), -1 /* any key slot */, key.data(), key.size(), flags | kRefresh);
                ok = r >= 0;
                if (!ok) std::fprintf(stderr, "zirah-travel-sweep: the encrypted disk's options: %s\n", std::strerror(-r));
            }
        }
        release(cd);
    }
    ::explicit_bzero(key.data(), key.size());
    ::dlclose(lib);
    return ok;
}

bool trim(int fd, dev_t dev, State *state)
{
    // A power cut or a stop must not leave it on: only the kernel's own end of everything comes in between
    sigset_t all, before;
    ::sigfillset(&all);
    ::sigprocmask(SIG_BLOCK, &all, &before);
    const std::string name = mapping(dev);
    uint32_t was = 0;
    const bool opened = name.empty() || discards(name, true, &was);
    bool done = false;
    if (opened) {
        struct fstrim_range range = {0, ~0ull, 0};
        done = ::ioctl(fd, FITRIM, &range) == 0;
        if (!done && (state->ssd || errno != EOPNOTSUPP)) std::fprintf(stderr, "zirah-travel-sweep: TRIM: %s\n", std::strerror(errno));
        if (!name.empty()) {
            ::sync();      // (what's still on its way)
            for (int i = 0; i < 5 && !discards(name, false, &was); ++i) ::sleep(1);
        }
    }
    state->trimmed = done;
    ::sigprocmask(SIG_SETMASK, &before, nullptr);
    return done;
}

// ---- the piece that stayed free ------------------------------------------------------------------

constexpr unsigned long long kSpare = 8ull << 20;

/** `n` more bytes of random into the file, from `at`. */
bool writeOver(int fd, const std::vector<char> &random, unsigned long long at, unsigned long long n)
{
    const unsigned long long end = at + n;
    while (at < end) {
        if (g_stop) return false;
        const ssize_t w = ::pwrite(fd, random.data(), size_t(std::min<unsigned long long>(random.size(), end - at)), off_t(at));
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        at += (unsigned long long)w;
    }
    return ::fdatasync(fd) == 0;
}

/**
 * The piece that stayed free is taken in one go (no writing yet, so it's a
 * moment's work), and the same amount of what's written over already is given
 * back for it in the same moment: there's never less room than before for
 * longer than that. Then it's written over at leisure. A second round gets
 * what the first one's spare was. `fill`: the big file, `size` bytes long.
 * Returns how much is left that nothing reached.
 */
unsigned long long rest(int home, int fill, unsigned long long size, const std::vector<char> &random, State *state)
{
    unsigned long long people = 0, all = 0;
    int done = -1;      // the round before: given back for this one
    for (unsigned long long spare : {kSpare * 16, kSpare}) {
        if (g_stop || !freeNow(home, &people, &all)) break;
        const unsigned long long want = people > spare ? (people - spare) & ~4095ull : 0;
        // (without as much to give back it would leave the computer without room)
        if (want < (4ull << 20) || (done < 0 && size < want)) break;
        const int fd = ::open("/home", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
        if (fd < 0) break;
        const bool taken = ::fallocate(fd, 0, 0, off_t(want)) == 0;
        if (done >= 0) { ::close(done); done = -1; }
        else if (taken && ::ftruncate(fill, off_t(size - want)) != 0) std::perror("zirah-travel-sweep: giving back");
        if (!taken || !writeOver(fd, random, 0, want)) { ::close(fd); return state->left; }
        done = fd;
        state->left = spare;
        state->done += want;
        state->total = state->done;
        state->write();
    }
    if (done >= 0) ::close(done);
    return state->left;
}
}

int main()
{
    if (::geteuid() != 0) return 2;
    struct sigaction sa = {};
    sa.sa_handler = onStop;
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);
    ::umask(077);

    State state;
    const int home = ::open("/home", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    struct stat st = {};
    unsigned long long people = 0, all = 0;
    if (home < 0 || ::fstat(home, &st) != 0 || !freeNow(home, &people, &all)) { std::perror("zirah-travel-sweep: /home"); state.write(); return 1; }
    const std::string queue = "/sys/dev/block/" + std::to_string(major(st.st_dev)) + ":" + std::to_string(minor(st.st_dev));
    std::string spins = readSmall(queue + "/queue/rotational");
    if (spins.empty()) spins = readSmall(queue + "/../queue/rotational");
    state.ssd = spins == "0";

    // ---- 1. the empty space
    const unsigned long long keep = std::min(std::max(1ull << 30, all / 100), std::max(256ull << 20, people / 4));
    state.left = keep;
    state.total = people > keep ? people - keep : 0;
    state.write();
    sayAlive();
    bool ok = true;
    const int fill = ::open("/home", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
    if (fill < 0) { std::perror("zirah-travel-sweep: a file for the empty space"); ok = false; }
    std::vector<char> random(4 << 20);
    for (size_t at = 0; at < random.size();) {
        const ssize_t n = ::getrandom(random.data() + at, random.size() - at, 0);
        if (n > 0) at += size_t(n);
        else if (errno != EINTR) { ok = false; break; }
    }
    unsigned long long written = 0, synced = 0;
    while (ok && !g_stop) {
        if (!freeNow(home, &people, &all) || people <= keep) break;      // somebody else needs room too: that's enough then
        const size_t n = size_t(std::min<unsigned long long>(random.size(), people - keep));
        if (n < 4096) break;
        const ssize_t w = ::write(fill, random.data(), n);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0 && errno == ENOSPC) break;
        if (w <= 0) { std::perror("zirah-travel-sweep: writing"); ok = false; break; }
        written += (unsigned long long)w;
        if (written - synced >= (256ull << 20)) {
            // Down to the disk, and out of the memory's copy: the computer stays usable
            if (::fdatasync(fill) != 0) { std::perror("zirah-travel-sweep: writing"); ok = false; break; }
            ::posix_fadvise(fill, off_t(synced), off_t(written - synced), POSIX_FADV_DONTNEED);
            synced = written;
            state.done = written;
            state.total = std::max(state.total, written);
            state.write();
        }
    }
    if (ok && fill >= 0 && ::fdatasync(fill) != 0) ok = false;
    state.done = written;
    if (!g_stop && ok) {
        state.total = written;
        state.left = rest(home, fill, written, random, &state);
    }
    if (fill >= 0) ::close(fill);
    ::syncfs(home);

    // ---- 2. the journal (ext4; another file system says it doesn't know this)
    __u32 flags = EXT4_IOC_CHECKPOINT_FLAG_ZEROOUT;
    struct statfs fs = {};
    if (!g_stop && ::fstatfs(home, &fs) == 0 && fs.f_type == 0xEF53) {
        state.journal = ::ioctl(home, EXT4_IOC_CHECKPOINT, &flags) == 0;
        if (!state.journal) { std::perror("zirah-travel-sweep: the journal"); ok = false; }
    }

    // ---- 3. TRIM. A disk without it: the writing over is what there is
    if (!g_stop) trim(home, st.st_dev, &state);

    state.finished = ok && !g_stop;
    state.write();
    ::close(home);
    return state.finished ? 0 : 1;
}
