// SPDX-License-Identifier: GPL-2.0-or-later
// zirah-virus-engine: compares files with ClamAV's list of known viruses.
// It's linked with ClamAV's library, which is GPL 2 only, so this one file is
// "GPL 2 or later" where the rest of Zirah is GPL 3 or later. It speaks to the
// rest only over a socket. Built by the add-on (mkosi/addons/viruscheck), not
// with the rest of src/.
//
// systemd starts one for each check (zirah-virus-engine@.service), behind
// walls: no network, none of anyone's files. It's handed files that are open
// already, to read only, and says one word about each (CONTRACT.md, "The
// engine, and its walls"). What it reads was made to break programs like this
// one, so it keeps nothing, knows no names, and ends with its connection.
//
//   zirah-virus-engine             with the socket from systemd
//   zirah-virus-engine --fd N      with a socket that's open already (tests)
#include <archive.h>
#include <archive_entry.h>
#include <clamav.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
constexpr size_t kMost = 4096;                              // bytes in one message
constexpr uint64_t kFile = 2147483647ULL;                   // ClamAV takes no file over 2 GB
constexpr uint64_t kUnpacked = 4ULL << 30;                  // out of one archive
constexpr uint32_t kInside = 100000;                        // files in one archive
constexpr uint32_t kTime = 10 * 60 * 1000;                  // ms for one file
constexpr int kIdle = 3 * 60 * 1000;                        // ms without a word from the other side

int g_sock = -1;
std::string g_list = "/var/lib/zirah-viruslist";
std::string g_tmp = "/var/tmp";
cl_engine *g_engine = nullptr;

// ---- saying things ------------------------------------------------------------------------

std::mutex g_saying;
void say(const std::string &line)
{
    std::lock_guard<std::mutex> lock(g_saying);
    while (::send(g_sock, line.data(), std::min(line.size(), kMost), MSG_NOSIGNAL) < 0) {
        if (errno == EINTR) continue;
        _exit(0);                                           // nobody listens any more
    }
}

[[noreturn]] void fail(const char *why)
{
    say(std::string("failed ") + why);
    // (said whole before the connection goes)
    ::shutdown(g_sock, SHUT_WR);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    _exit(1);
}

// ---- one file -------------------------------------------------------------------------------

struct Job
{
    std::string id, password;
    int fd = -1;
    bool unlock = false;
};

// What ClamAV's library is told about the scan that's on: how many files it saw inside
struct Looking
{
    const std::string *id;
    uint64_t inside = 0;
    std::chrono::steady_clock::time_point said{};
};

void saw(Looking *l)
{
    ++l->inside;
    const auto now = std::chrono::steady_clock::now();
    if (l->inside < 2 || now - l->said < std::chrono::milliseconds(400)) return;
    l->said = now;
    say("inside " + *l->id + ' ' + std::to_string(l->inside));
}

// For every file ClamAV looks at, and each one it unpacks from it
cl_error_t onFile(int, const char *, const char **, size_t, const char *, size_t, const char *, uint32_t recursion, uint32_t, void *context)
{
    if (context && recursion > 0) saw(static_cast<Looking *>(context));
    return CL_CLEAN;
}

struct Verdict
{
    std::string word = "clean", name;
    uint64_t bytes = 0;
};

bool begins(const char *s, const char *with) { return std::strncmp(s, with, std::strlen(with)) == 0; }

Verdict scan(int fd, Looking *looking)
{
    cl_scan_options how{};
    how.general = CL_SCAN_GENERAL_HEURISTICS;
    how.parse = CL_SCAN_PARSE_ARCHIVE | CL_SCAN_PARSE_ELF | CL_SCAN_PARSE_PDF | CL_SCAN_PARSE_SWF | CL_SCAN_PARSE_HWP3 | CL_SCAN_PARSE_XMLDOCS
                | CL_SCAN_PARSE_MAIL | CL_SCAN_PARSE_OLE2 | CL_SCAN_PARSE_HTML | CL_SCAN_PARSE_PE | CL_SCAN_PARSE_ONENOTE | CL_SCAN_PARSE_IMAGE
                | CL_SCAN_PARSE_IMAGE_FUZZY_HASH;
    // Not guesses about viruses: only these two, "it has a password" and "it's too much"
    how.heuristic = CL_SCAN_HEURISTIC_ENCRYPTED_ARCHIVE | CL_SCAN_HEURISTIC_ENCRYPTED_DOC | CL_SCAN_HEURISTIC_EXCEEDS_MAX;
    const char *name = nullptr;
    unsigned long blocks = 0;
    const cl_error_t r = cl_scandesc_callback(fd, nullptr, &name, &blocks, g_engine, &how, looking);
    Verdict v;
    v.bytes = uint64_t(blocks) * CL_COUNT_PRECISION;
    if (r == CL_VIRUS) {
        const char *n = name ? name : "";
        if (begins(n, "Heuristics.Encrypted")) v.word = "locked";
        else if (begins(n, "Heuristics.Limits")) v.word = "big";
        else if (begins(n, "Heuristics.")) v.word = "clean";   // a guess isn't a known virus
        else {
            v.word = "known";
            v.name = n;
        }
    } else if (r == CL_EMAXREC || r == CL_EMAXSIZE || r == CL_EMAXFILES || r == CL_ETIMEOUT) {
        v.word = "big";
    } else if (r != CL_CLEAN && r != CL_SUCCESS) {
        v.word = "damaged";
    }
    return v;
}

// ---- archives opened here: one with a password, and RAR -------------------------------------------
// ClamAV can't use a password, and Debian's has no RAR (its reader isn't free
// software); libarchive does both. Each file inside goes to a file without a
// name, and from there through the same check.

bool isRar(int fd)
{
    char head[8] = {};
    return ::pread(fd, head, sizeof head, 0) >= 7 && std::memcmp(head, "Rar!\x1a\x07", 6) == 0;
}

Verdict unpack(int fd, const std::string &password, Looking *looking)
{
    const auto began = std::chrono::steady_clock::now();
    Verdict v;
    const int own = ::fcntl(fd, F_DUPFD_CLOEXEC, 3);
    if (own < 0) return {"damaged", {}, 0};
    ::lseek(own, 0, SEEK_SET);
    archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_all(a);
    if (!password.empty()) archive_read_add_passphrase(a, password.c_str());
    const auto trouble = [&]() -> std::string {
        const char *e = archive_error_string(a);
        const std::string s = e ? e : "";
        if (s.find("ncorrect passphrase") != std::string::npos) return "password";
        if (s.find("assphrase required") != std::string::npos) return "locked";
        if (s.find("ncrypt") != std::string::npos || s.find("ecrypt") != std::string::npos) return password.empty() ? "locked" : "cant";
        return "damaged";
    };
    uint32_t files = 0;
    if (archive_read_open_fd(a, own, 1 << 20) != ARCHIVE_OK) {
        v.word = trouble();
    } else {
        std::vector<char> part(1 << 20);
        for (;;) {
            archive_entry *e = nullptr;
            const int r = archive_read_next_header(a, &e);
            if (r == ARCHIVE_EOF) break;
            if (r != ARCHIVE_OK && r != ARCHIVE_WARN) {
                v.word = trouble();
                break;
            }
            if (archive_entry_filetype(e) != AE_IFREG) continue;
            if (++files > kInside || std::chrono::steady_clock::now() - began > std::chrono::milliseconds(kTime)) {
                v.word = "big";
                break;
            }
            saw(looking);
            const int out = ::open(g_tmp.c_str(), O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
            if (out < 0) {
                v.word = "damaged";
                break;
            }
            uint64_t size = 0;
            std::string bad;
            for (;;) {
                const la_ssize_t n = archive_read_data(a, part.data(), part.size());
                if (n == 0) break;
                if (n < 0) {
                    bad = trouble();
                    break;
                }
                size += uint64_t(n);
                v.bytes += uint64_t(n);
                if (size > kFile || v.bytes > kUnpacked) {
                    bad = "big";
                    break;
                }
                for (la_ssize_t at = 0; at < n;) {
                    const ssize_t w = ::write(out, part.data() + at, size_t(n - at));
                    if (w < 0 && errno == EINTR) continue;
                    if (w <= 0) {
                        bad = "big";
                        break;
                    }
                    at += w;
                }
                if (!bad.empty()) break;
            }
            Verdict one;
            if (bad.empty() || bad == "damaged") one = scan(out, looking);   // (what could be read is still looked at)
            ::close(out);
            if (one.word == "known") {
                v.word = one.word;
                v.name = one.name;
                break;
            }
            if (bad == "password" || bad == "big") {
                v.word = bad;
                break;
            }
            if (!bad.empty()) v.word = bad;
            else if (one.word != "clean") v.word = one.word == "locked" ? "cant" : one.word;
        }
    }
    archive_read_free(a);
    ::close(own);
    return v;
}

void look(Job &job)
{
    Looking looking{&job.id};
    struct stat st{};
    Verdict v;
    if (::fstat(job.fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        v.word = "damaged";
    } else if (uint64_t(st.st_size) > kFile) {
        v.word = "big";
    } else if (job.unlock) {
        v = unpack(job.fd, job.password, &looking);
    } else {
        v = scan(job.fd, &looking);
        if (v.word == "clean" && isRar(job.fd)) v = unpack(job.fd, {}, &looking);
    }
    if (!job.password.empty()) explicit_bzero(job.password.data(), job.password.size());
    ::close(job.fd);
    // (to the end at most: ClamAV counts what it unpacks as well)
    const uint64_t bytes = uint64_t(st.st_size) > v.bytes ? uint64_t(st.st_size) : v.bytes;
    for (char &c : v.name)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    say("done " + job.id + ' ' + v.word + ' ' + std::to_string(v.word == "big" ? 0 : bytes) + '\n' + v.name.substr(0, 400));
}

// ---- those who look ------------------------------------------------------------------------------

std::mutex g_queueing;
std::condition_variable g_more;
std::deque<Job> g_queue;

void worker()
{
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(g_queueing);
            g_more.wait(lock, [] { return !g_queue.empty(); });
            job = std::move(g_queue.front());
            g_queue.pop_front();
        }
        look(job);
    }
}

// ---- the list -----------------------------------------------------------------------------------

std::atomic<int> g_said{-1};
void loaded(int thousandths)
{
    const int last = g_said.load();
    if (thousandths <= last + 9 && thousandths < 1000) return;
    g_said = thousandths;
    say("loading " + std::to_string(thousandths));
}
cl_error_t onLoad(size_t total, size_t now, void *) { if (total) loaded(int(now * 700 / total)); return CL_SUCCESS; }
cl_error_t onCompile(size_t total, size_t now, void *) { if (total) loaded(700 + int(now * 290 / total)); return CL_SUCCESS; }
void quiet(cl_msg, const char *, const char *, void *) {}

// When ClamAV made the newest part of the list
long long listed()
{
    long long newest = 0;
    DIR *d = ::opendir(g_list.c_str());
    if (!d) return 0;
    while (const dirent *e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() < 5 || (n.compare(n.size() - 4, 4, ".cvd") != 0 && n.compare(n.size() - 4, 4, ".cld") != 0)) continue;
        if (cl_cvd *head = cl_cvdhead((g_list + '/' + n).c_str())) {
            newest = std::max(newest, static_cast<long long>(head->stime));
            cl_cvdfree(head);
        }
    }
    ::closedir(d);
    return newest;
}

unsigned int load()
{
    cl_set_clcb_msg(quiet);
    if (cl_init(CL_INIT_DEFAULT) != CL_SUCCESS || !(g_engine = cl_engine_new())) fail("memory");
    cl_engine_set_str(g_engine, CL_ENGINE_TMPDIR, g_tmp.c_str());
    cl_engine_set_num(g_engine, CL_ENGINE_MAX_SCANSIZE, (long long)kUnpacked);
    cl_engine_set_num(g_engine, CL_ENGINE_MAX_FILESIZE, (long long)kFile);
    cl_engine_set_num(g_engine, CL_ENGINE_MAX_FILES, kInside);
    cl_engine_set_num(g_engine, CL_ENGINE_MAX_SCANTIME, kTime);
    cl_engine_set_clcb_sigload_progress(g_engine, onLoad, nullptr);
    cl_engine_set_clcb_engine_compile_progress(g_engine, onCompile, nullptr);
    cl_engine_set_clcb_file_inspection(g_engine, onFile);
    unsigned int known = 0;
    // Signed by ClamAV only; its small programs (bytecode) run in ClamAV's own interpreter
    cl_error_t r = cl_load(g_list.c_str(), g_engine, &known, CL_DB_PHISHING | CL_DB_BYTECODE | CL_DB_OFFICIAL_ONLY);
    if (r == CL_SUCCESS && known > 0) r = cl_engine_compile(g_engine);
    if (r == CL_EMEM) fail("memory");
    if (r != CL_SUCCESS || known == 0) fail("list");
    return known;
}

// ---- listening ------------------------------------------------------------------------------------

// The other side went (Stop, or its window was closed): nothing more to do
void untilGone()
{
    pollfd p{g_sock, POLLRDHUP, 0};
    for (;;) {
        const int r = ::poll(&p, 1, -1);
        if (r < 0 && errno == EINTR) continue;
        if (r > 0 && (p.revents & (POLLRDHUP | POLLHUP | POLLERR))) _exit(0);
        p.revents = 0;
    }
}

bool goodId(const std::string &id) { return !id.empty() && id.size() <= 20 && id.find_first_not_of("0123456789") == std::string::npos; }

void listen(size_t most)
{
    for (;;) {
        // Not more than it can have open at once
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(g_queueing);
                if (g_queue.size() < most) break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        pollfd p{g_sock, POLLIN, 0};
        const int r = ::poll(&p, 1, kIdle);
        if (r < 0 && errno == EINTR) continue;
        if (r == 0) continue;   // (files are still being looked at, or the person is typing a password)
        char text[kMost], control[CMSG_SPACE(sizeof(int) * 4)];
        iovec part{text, sizeof text};
        msghdr m{};
        m.msg_iov = &part;
        m.msg_iovlen = 1;
        m.msg_control = control;
        m.msg_controllen = sizeof control;
        const ssize_t n = ::recvmsg(g_sock, &m, MSG_CMSG_CLOEXEC);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) _exit(0);
        std::vector<int> fds;
        for (cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                const size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                for (size_t i = 0; i < count; ++i) {
                    int fd;
                    std::memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof fd);
                    fds.push_back(fd);
                }
            }
        std::string line(text, size_t(n));
        explicit_bzero(text, sizeof text);
        const size_t end = line.find('\n');
        const std::string head = line.substr(0, end);
        const size_t gap = head.find(' ');
        Job job;
        const std::string verb = head.substr(0, gap);
        if (gap != std::string::npos) job.id = head.substr(gap + 1);
        job.unlock = verb == "unlock";
        if (job.unlock && end != std::string::npos) job.password = line.substr(end + 1);
        explicit_bzero(line.data(), line.size());
        if ((verb != "file" && verb != "unlock") || !goodId(job.id) || fds.size() != 1) {
            for (const int fd : fds) ::close(fd);
            continue;
        }
        job.fd = fds[0];
        {
            std::lock_guard<std::mutex> lock(g_queueing);
            g_queue.push_back(std::move(job));
        }
        g_more.notify_one();
    }
}
}   // namespace

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--fd" && i + 1 < argc) g_sock = std::atoi(argv[++i]);
        else if (a == "--list" && i + 1 < argc) g_list = argv[++i];
        else if (a == "--version") {
            std::printf("zirah-virus-engine 1, ClamAV %s\n", cl_retver());
            return 0;
        }
    }
    if (const char *t = std::getenv("TMPDIR"); t && *t == '/') g_tmp = t;
    if (g_sock < 0) {
        const char *pid = std::getenv("LISTEN_PID"), *fds = std::getenv("LISTEN_FDS");
        if (pid && fds && std::atol(pid) == ::getpid() && std::atoi(fds) == 1) g_sock = 3;
    }
    struct stat st{};
    if (g_sock < 0 || ::fstat(g_sock, &st) != 0 || !S_ISSOCK(st.st_mode)) {
        std::fprintf(stderr, "zirah-virus-engine is started by systemd (zirah-virus-engine.socket)\n");
        return 2;
    }
    ::fcntl(g_sock, F_SETFD, FD_CLOEXEC);
    ::prctl(PR_SET_DUMPABLE, 0);                            // no memory of a file left behind by a crash
    ::unsetenv("LISTEN_PID");
    ::unsetenv("LISTEN_FDS");

    say(std::string("hello 1 ClamAV/") + cl_retver());
    std::thread(untilGone).detach();
    const unsigned int known = load();
    // As many at once as half the processors, four at most: the rest of the computer stays quick
    const unsigned int cores = std::max(1u, std::thread::hardware_concurrency());
    const unsigned int at = std::max(1u, std::min(4u, cores / 2));
    for (unsigned int i = 0; i < at; ++i) std::thread(worker).detach();
    loaded(1000);
    say("ready " + std::to_string(known) + ' ' + std::to_string(listed()) + ' ' + std::to_string(at));
    listen(at + 1);
}
