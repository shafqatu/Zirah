// zirah-office-render: exact pages of an office file, drawn by the editor
// (LibreOffice, the "office" add-on) without a window, in walls of its own
// (zirah-seal spec "office-render": no screen, no network, nothing of the
// person's shown; AppArmor's zirah.office-render: no home folder at all).
// A copy comes in on stdin and goes into this start's own /tmp; the PDF goes
// out on stdout. Zirah Office's viewer, Quick Look and printing take it to
// Zirah's safe PDF reader (zirah-pdf-render) for the pages.
//
//   zirah-office-render --name NAME [--to pdf|docx|xlsx|pptx|odt|ods|odp] < FILE > OUT
//
// Caps: 300 MB in, 20 seconds (40 for the very first start, which makes its
// settings), 1.5 GB of memory. Exit 3: no editor; 4: it took too long; 5: it
// couldn't be converted. Macros never run (the add-on's locked settings).
#include "seal.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vector>

namespace
{
const char *kSoffice = "/usr/lib/libreoffice/program/soffice";
const char *kWork = "/tmp/zirah-render";
constexpr long long kInputCap = 300LL << 20;

bool writeAll(int fd, const char *p, size_t n)
{
    while (n > 0) {
        const ssize_t w = ::write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        p += w;
        n -= size_t(w);
    }
    return true;
}

// The extension, from the few office kinds (anything else: refused)
std::string extensionOf(const std::string &name)
{
    static const char *known[] = {"docx", "docm", "dotx", "doc", "dot", "odt", "ott", "rtf", "xlsx", "xlsm", "xltx", "xls", "xlt", "ods", "ots",
                                  "pptx", "pptm", "ppsx", "potx", "ppt", "pps", "pot", "odp", "otp", "odg"};
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return "";
    std::string ext = name.substr(dot + 1);
    for (char &c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (const char *k : known)
        if (ext == k) return ext;
    return "";
}

double now()
{
    timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return double(ts.tv_sec) + ts.tv_nsec / 1e9;
}
}

int main(int argc, char **argv)
{
    zirah::seal("office-render", argc, argv);
    std::string name, to = "pdf";
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--name") && i + 1 < argc) name = argv[++i];
        else if (!std::strcmp(argv[i], "--to") && i + 1 < argc) to = argv[++i];
        else {
            std::fprintf(stderr, "usage: zirah-office-render --name NAME [--to pdf|docx|xlsx|pptx|odt|ods|odp] < FILE > OUT\n");
            return 2;
        }
    }
    static const char *targets[] = {"pdf", "docx", "xlsx", "pptx", "odt", "ods", "odp"};
    bool okTarget = false;
    for (const char *t : targets) okTarget = okTarget || to == t;
    const std::string ext = extensionOf(name);
    if (!okTarget || ext.empty()) {
        std::fprintf(stderr, "zirah-office-render: not an office file it converts\n");
        return 2;
    }
    struct stat st{};
    if (::stat(kSoffice, &st) != 0) return 3;

    const std::string work = kWork, in = work + "/in", out = work + "/out";
    ::mkdir(work.c_str(), 0700);
    ::mkdir(in.c_str(), 0700);
    ::mkdir(out.c_str(), 0700);
    const std::string file = in + "/document." + ext;
    {
        const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) return 5;
        char buf[256 * 1024];
        long long total = 0;
        for (ssize_t n; (n = ::read(STDIN_FILENO, buf, sizeof buf)) != 0;) {
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) return 5;
            total += n;
            if (total > kInputCap || !writeAll(fd, buf, size_t(n))) return 5;
        }
        ::close(fd);
    }
    const bool firstStart = ::stat((work + "/profile").c_str(), &st) != 0;
    const pid_t pid = ::fork();
    if (pid < 0) return 5;
    if (pid == 0) {
        ::setsid();
        const rlimit mem{1536ULL << 20, 1536ULL << 20};
        ::setrlimit(RLIMIT_DATA, &mem);
        const int devnull = ::open("/dev/null", O_RDWR);
        ::dup2(devnull, STDIN_FILENO);
        ::dup2(devnull, STDOUT_FILENO);   // stdout is the PDF's way out: LibreOffice says nothing on it
        ::setenv("SAL_USE_VCLPLUGIN", "svp", 1);
        ::setenv("HOME", work.c_str(), 1);
        ::setenv("OSL_SOCKET_PATH", work.c_str(), 1);
        ::unsetenv("WAYLAND_DISPLAY");
        ::unsetenv("DISPLAY");
        ::unsetenv("LD_PRELOAD");
        ::unsetenv("LD_LIBRARY_PATH");
        const std::string profile = "-env:UserInstallation=file://" + work + "/profile";
        std::vector<std::string> args{kSoffice, "--headless", "--invisible", "--norestore", "--nolockcheck", "--nodefault", "--nologo",
                                      profile, "--convert-to", to, "--outdir", out, file};
        std::vector<char *> argvOut;
        for (std::string &a : args) argvOut.push_back(a.data());
        argvOut.push_back(nullptr);
        ::execv(kSoffice, argvOut.data());
        ::_exit(127);
    }
    const double limit = firstStart ? 40 : 20;
    const double start = now();
    int status = 0;
    for (;;) {
        const pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (now() - start > limit) {
            ::kill(-pid, SIGKILL);
            ::waitpid(pid, &status, 0);
            std::fprintf(stderr, "zirah-office-render: it took longer than %.0f seconds\n", limit);
            return 4;
        }
        ::usleep(50 * 1000);
    }
    // Helpers LibreOffice left behind (oosplash's child): gone with the group
    ::kill(-pid, SIGKILL);
    const std::string result = out + "/document." + to;
    const int fd = ::open(result.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        std::fprintf(stderr, "zirah-office-render: LibreOffice couldn't convert it\n");
        return 5;
    }
    char buf[256 * 1024];
    for (ssize_t n; (n = ::read(fd, buf, sizeof buf)) > 0;)
        if (!writeAll(STDOUT_FILENO, buf, size_t(n))) return 5;
    ::close(fd);
    return 0;
}
