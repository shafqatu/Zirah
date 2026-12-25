// A small stand-in for libFuzzer, for when clang isn't there (gcc builds with
// ASan + UBSan, scripts/fuzz.sh): runs every seed once, then changes them at
// random for a while and runs those. No coverage guidance, so it finds less
// than libFuzzer, but the same LLVMFuzzerTestOneInput() runs under both.
//
//   fuzz-X [-seconds=N] [-max_len=N] [-timeout=N] [-out=DIR] SEED_DIR_OR_FILE...
//
// A sanitizer's stop, a crash or a run longer than -timeout leaves the input
// that did it in DIR (crash-<hash>, timeout-<hash>); give that file alone to
// run it again.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <random>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
extern "C" __attribute__((weak)) int LLVMFuzzerInitialize(int *argc, char ***argv);
extern "C" void __sanitizer_set_death_callback(void (*callback)(void));

namespace
{
std::vector<uint8_t> g_current;   // the input running now
std::string g_out = ".";
int g_timeout = 10;

uint64_t fnv(const std::vector<uint8_t> &d)
{
    uint64_t h = 1469598103934665603ull;
    for (uint8_t c : d) h = (h ^ c) * 1099511628211ull;
    return h;
}

// Signal-safe enough: write(2) only, names made without allocating
void keep(const char *kind)
{
    char name[600];
    const uint64_t h = fnv(g_current);
    std::snprintf(name, sizeof name, "%s/%s-%016llx", g_out.c_str(), kind, (unsigned long long)h);
    const int fd = ::open(name, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd >= 0) {
        size_t off = 0;
        while (off < g_current.size()) {
            const ssize_t n = ::write(fd, g_current.data() + off, g_current.size() - off);
            if (n <= 0) break;
            off += size_t(n);
        }
        ::close(fd);
        const char msg[] = "\n==fuzz== the input is kept in ";
        (void)!::write(2, msg, sizeof msg - 1);
        (void)!::write(2, name, std::strlen(name));
        (void)!::write(2, "\n", 1);
    }
}
void onDeath() { keep("crash"); }
void onAlarm(int) { keep("timeout"); const char m[] = "==fuzz== one run took too long\n"; (void)!::write(2, m, sizeof m - 1); ::_exit(77); }
void onSegv(int sig) { keep("crash"); ::signal(sig, SIG_DFL); ::raise(sig); }

void run(const std::vector<uint8_t> &in)
{
    g_current = in;
    ::alarm(unsigned(g_timeout));
    // A copy of exactly its size, so reading past the end is seen
    std::vector<uint8_t> exact(in);
    LLVMFuzzerTestOneInput(exact.empty() ? nullptr : exact.data(), exact.size());
    ::alarm(0);
}

bool readFile(const std::string &p, std::vector<uint8_t> &out)
{
    FILE *f = std::fopen(p.c_str(), "rb");
    if (!f) return false;
    out.clear();
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return true;
}

void addSeeds(const std::string &path, std::vector<std::vector<uint8_t>> &seeds)
{
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = ::opendir(path.c_str());
        if (!d) return;
        std::vector<std::string> names;
        while (dirent *e = ::readdir(d))
            if (e->d_name[0] != '.') names.emplace_back(e->d_name);
        ::closedir(d);
        std::sort(names.begin(), names.end());
        for (const auto &n : names) addSeeds(path + "/" + n, seeds);
    } else {
        std::vector<uint8_t> d;
        if (readFile(path, d)) seeds.push_back(std::move(d));
    }
}

// Values that often break parsers: limits, signs, big lengths written as text
const char *const kTokens[] = {"0", "-1", "4294967295", "4294967296", "18446744073709551615", "9223372036854775807",
                               "-9223372036854775808", "1e308", "NaN", "\r\n", "\r\n\r\n", "\n", "\"", "\\", "{", "}",
                               "[", "]", ":", ",", "null", "true", "%n%s", "\xff\xfe", "\0", "../", "%00",
                               "Content-Length: ", "Transfer-Encoding: chunked\r\n", "\xc3\x28", "\xf4\x90\x80\x80"};

std::vector<uint8_t> mutate(std::vector<uint8_t> d, const std::vector<std::vector<uint8_t>> &seeds, std::mt19937_64 &rng, size_t maxLen)
{
    auto pick = [&](size_t n) { return n ? size_t(rng() % n) : 0; };
    const int ops = 1 + int(rng() % 8);
    for (int i = 0; i < ops; ++i) {
        switch (rng() % 9) {
        case 0: if (!d.empty()) d[pick(d.size())] ^= uint8_t(1u << (rng() % 8)); break;
        case 1: if (!d.empty()) d[pick(d.size())] = uint8_t(rng()); break;
        case 2: { const size_t at = pick(d.size() + 1); const size_t n = 1 + pick(16); for (size_t k = 0; k < n; ++k) d.insert(d.begin() + at, uint8_t(rng())); break; }
        case 3: if (!d.empty()) { const size_t at = pick(d.size()); const size_t n = 1 + pick(std::min<size_t>(d.size() - at, 64)); d.erase(d.begin() + at, d.begin() + at + n); } break;
        case 4: if (!d.empty()) { const size_t at = pick(d.size()); const size_t n = 1 + pick(std::min<size_t>(d.size() - at, 64)); std::vector<uint8_t> part(d.begin() + at, d.begin() + at + n); d.insert(d.begin() + pick(d.size() + 1), part.begin(), part.end()); } break;
        case 5: { const char *t = kTokens[pick(sizeof kTokens / sizeof *kTokens)]; const size_t n = std::max<size_t>(1, std::strlen(t)); d.insert(d.begin() + pick(d.size() + 1), t, t + n); break; }
        case 6: if (!seeds.empty()) { const auto &o = seeds[pick(seeds.size())]; if (!o.empty()) { const size_t from = pick(o.size()); d.resize(pick(d.size() + 1)); d.insert(d.end(), o.begin() + from, o.end()); } } break;
        case 7: if (d.size() >= 4) { const size_t at = pick(d.size() - 3); const uint32_t v[] = {0, 0xffffffffu, 0x7fffffffu, 0x80000000u, 0x10000u, 0xffffu}; std::memcpy(d.data() + at, &v[pick(6)], 4); } break;
        case 8: if (!d.empty()) d.resize(pick(d.size())); break;
        }
    }
    if (d.size() > maxLen) d.resize(maxLen);
    return d;
}
}   // namespace

int main(int argc, char **argv)
{
    long seconds = 60, maxLen = 1 << 16;
    std::vector<std::string> paths;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.rfind("-seconds=", 0) == 0) seconds = std::atol(a.c_str() + 9);
        else if (a.rfind("-max_len=", 0) == 0) maxLen = std::atol(a.c_str() + 9);
        else if (a.rfind("-timeout=", 0) == 0) g_timeout = std::atoi(a.c_str() + 9);
        else if (a.rfind("-out=", 0) == 0) g_out = a.substr(5);
        else if (a[0] != '-') paths.push_back(a);
    }
    if (LLVMFuzzerInitialize) LLVMFuzzerInitialize(&argc, &argv);
    __sanitizer_set_death_callback(onDeath);
    ::signal(SIGALRM, onAlarm);
    // On a stack of their own: a run out of stack (deep recursion) is a
    // SIGSEGV with no room left for the handler on the program's own
    static char altStack[1 << 16];
    stack_t ss{};
    ss.ss_sp = altStack;
    ss.ss_size = sizeof altStack;
    ::sigaltstack(&ss, nullptr);
    struct sigaction sa{};
    sa.sa_handler = onSegv;
    sa.sa_flags = SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    for (const int sig : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE})
        ::sigaction(sig, &sa, nullptr);

    std::vector<std::vector<uint8_t>> seeds;
    for (const auto &p : paths) addSeeds(p, seeds);
    // One file alone: run it once (to see a kept input fail again)
    if (paths.size() == 1 && seeds.size() == 1) {
        struct stat st{};
        if (::stat(paths[0].c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) {
            run(seeds[0]);
            std::fprintf(stderr, "==fuzz== ran %s once: no fault\n", paths[0].c_str());
            return 0;
        }
    }
    if (seeds.empty()) seeds.emplace_back();
    for (const auto &s : seeds) run(s);
    std::fprintf(stderr, "==fuzz== %zu seeds ran clean; now changed inputs for %ld s\n", seeds.size(), seconds);

    std::mt19937_64 rng(std::random_device{}());
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    unsigned long long runs = 0;
    while (std::chrono::steady_clock::now() < end) {
        for (int k = 0; k < 64; ++k, ++runs)
            run(mutate(seeds[size_t(rng() % seeds.size())], seeds, rng, size_t(maxLen)));
    }
    std::fprintf(stderr, "==fuzz== %llu changed inputs, no fault (%llu a second)\n", runs, runs / (unsigned long long)std::max(1L, seconds));
    return 0;
}
