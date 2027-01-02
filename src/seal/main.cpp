// zirah-seal: starts one of Zirah's walled apps behind walls that Zirah's
// kernel (Debian's 6.12) really enforces (docs/design.md, "Sealed apps").
//
//   zirah-seal SPEC -- ARGS…     start SPEC's program with ARGS behind its walls
//
// Why: AppArmor's file and network rules hold on 6.12, but its unix-socket and
// D-Bus rules don't (they came upstream later), so a taken-over Zirah Reader or
// Mail could still connect to the session bus or systemd's private socket and
// have any program started. Here those sockets are simply not there:
//
//   - a user namespace (the person's own number mapped to itself, nothing
//     else; no rights outside it) and a mount namespace of the app's own, in
//     which /run/user/<uid> is the app's own folder
//     (/run/user/<uid>/zirah-apps/<spec>, shared by its copies, so a second
//     start still finds the first's socket) showing only what its spec names:
//     the Wayland socket, zirah-open's socket, its own folders. No session
//     bus, no systemd, no keys agents, no PipeWire, no Podman;
//   - a /tmp of its own (other programs' sockets live in the shared one);
//   - the system bus, seatd, sshd's local socket and systemd's credentials
//     service covered over; without network (or names: spec remote-line) also
//     systemd-resolved (names can carry data out) and Avahi;
//   - for specs without network: a network namespace of its own, with nothing
//     in it (no network, and no abstract sockets at all); for all, an IPC
//     namespace (no other programs' System V shared memory or queues);
//   - Landlock (ABI 6): no abstract unix sockets made outside the app, no
//     signals to processes outside it; for Zirah Remote's line, TCP only to
//     take connections on its port, and with a relay, to connect to port 443
//     (spec remote-line-relay; which addresses is the firewall's: the app
//     firewall's rule, and in the kernel's, the line's scope's: the security
//     service's own table, inet zirah_line);
//   - a seccomp filter: no new namespaces (so no undoing the above), no
//     mounts, ptrace, BPF, keys, io_uring or kernel modules.
//
// The app's AppArmor profile still applies as before (zirah-seal starts it
// with px, so the profile attaches to the program as usual). The app runs
// with no capabilities: the person's number isn't 0 in the namespace, so the
// kernel drops the namespace's rights at exec.
//
// Apps call it themselves first thing (src/common/seal.h): a start that
// isn't sealed yet comes here and starts again, sealed. Anything that fails
// stops the start (exit 70): an app is never started without its walls.
#include <cctype>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <netinet/in.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <termios.h>
#include <unistd.h>
#ifdef ZIRAH_SEAL_TESTS
#include <sys/wait.h>
#endif

#if defined(__x86_64__)
#define SEAL_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define SEAL_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#error "zirah-seal's seccomp filter is written for x86_64 and aarch64"
#endif

#ifndef __NR_mount_setattr
#define __NR_mount_setattr -1
#endif
#ifndef __NR_open_tree_attr
#define __NR_open_tree_attr -1
#endif
#ifndef __NR_kexec_file_load
#define __NR_kexec_file_load -1
#endif
#ifndef __NR_lookup_dcookie
#define __NR_lookup_dcookie -1
#endif
#ifndef __NR_nfsservctl
#define __NR_nfsservctl -1
#endif

namespace
{
constexpr int kFailed = 70;

// ---- What each app may see -------------------------------------------------------

// An entry of /run/user/<uid> shown to the app at the same place
struct Shown
{
    const char *name;
    bool writable;   // otherwise read only
    bool make;       // a folder made (0700) when it isn't there yet, so it's shared once it is
};

struct Spec
{
    const char *name;      // as the app asks for it
    const char *program;   // what is started, by its full path
    bool screen;           // the Wayland socket ($WAYLAND_DISPLAY)
    bool network;          // false: a network namespace of its own, with nothing in it
    std::vector<Shown> shown;
    // A /tmp shared by the app's copies (its own folder's .tmp) instead of a
    // fresh one: LibreOffice 26.8 keeps the pipe between its copies in /tmp, so
    // a second start must see the first's (spec "office")
    bool sharedTmp = false;
    // >0: TCP only to accept connections on this port (Landlock): it may take
    // no other TCP port, and connect to nothing over TCP, anywhere
    int tcpListenOnly = 0;
    // With network but no name lookups (systemd-resolved, Avahi covered over as
    // for specs without network): a lookup is sent by resolved, not the app, so
    // it would pass by the app's own firewall rules (spec "remote-line", whose
    // rules let it reach no one but a relay; it never looks up a name)
    bool noNames = false;
    // >0 (with tcpListenOnly): connect() over TCP to this port too, at any
    // address (Landlock knows ports, not addresses: the app firewall's rule
    // for the app says which), and still to no other port. Spec
    // "remote-line-relay": the relay's TCP 443 (src/remote/CONTRACT.md
    // "Through a relay"). TCP Fast Open and other streams stay refused
    int tcpConnectOnly = 0;
};

// zirah-open: the opener's socket (zirah-open.socket), so links and Files
// work. zirah-print-jobs: the shell's printing card. zirah-mail: the
// attachments Mail opened, which the others are asked to show.
const std::vector<Spec> &specs()
{
    static const std::vector<Spec> all{
        // Zirah Reader: no network; the pages Zirah Scan hands over, to read
        // (zirah-scan-out: Zirah Scan writes there, the helper never)
        {"reader", "/usr/bin/zirah-reader", true, false,
         {{"zirah-scan-out", false, true}, {"zirah-open", false, false}, {"zirah-print-jobs", true, true}, {"zirah-mail", false, true},
          // Spell check everywhere (src/spell): notes and PDF forms
          {"zirah-spell", false, false}}},
        // Zirah Scan: no network (scanners' and phones' part runs as its own
        // service: zirah-scan-helper.socket); its folder, shared with that
        // helper; the hand-off folder Zirah Reader reads finished pages from
        {"scan", "/usr/bin/zirah-scan", true, false,
         {{"zirah-scan", true, true}, {"zirah-scan-helper", false, false}, {"zirah-scan-out", true, true}, {"zirah-open", false, false}}},
        // Mail: the network, and the keyring's own socket for account passwords
        {"mail", "/usr/bin/zirah-mail", true, true,
         {{"zirah-mail", true, true}, {"zirah-keyring", false, false}, {"zirah-open", false, false}, {"zirah-print-jobs", true, true},
          // Calendar and Contacts' service, its narrow door for Mail only (src/pim/core/wire.h)
          {"zirah-pim-mail", false, true},
          // Spell check everywhere (src/spell): the subject and the message
          {"zirah-spell", false, false}}},
        // Calendar and Contacts' service (src/pim): no screen; the network to the
        // person's account servers, its two sockets' folders, the keyring's socket
        {"pim", "/usr/libexec/zirah-pim", false, true,
         {{"zirah-pim", true, true}, {"zirah-pim-mail", true, true}, {"zirah-keyring", false, false}}},
        // Zirah Pictures: no network; search by meaning's narrow door for it (which
        // pictures show a red car: src/search/service/picturesdoor.h)
        {"pictures", "/usr/bin/zirah-pictures", true, false,
         {{"zirah-open", false, false}, {"zirah-print-jobs", true, true}, {"zirah-mail", false, true}, {"zirah-search-pictures", false, true}}},
        // Zirah Camera: no network; PipeWire's socket (the cameras, and the
        // microphone while filming; the top bar's light names it), and its own
        // folder, where Contacts' "Take one…" picture waits to be picked up
        {"camera", "/usr/bin/zirah-camera", true, false, {{"pipewire-0", false, false}, {"zirah-open", false, false}}},
        // Zirah Clocks' alarm keeper (src/clocks): no screen, no network; its
        // socket's folder (the app, the shell and the lock screen connect) and
        // PipeWire's sockets (it rings, and turns the speakers up for the ring)
        {"clocks", "/usr/libexec/zirah-clocks-agent", false, false,
         {{"zirah-clocks", true, true}, {"pipewire-0", false, false}, {"pipewire-0-manager", false, false}}},
        // Files' previews of rare picture kinds and of videos: no screen, no
        // network, nothing but the folder the preview is written to
        {"pictures-preview", "/usr/bin/zirah-pictures", false, false, {{"zirah-files-previews", true, true}}},
        {"video-preview", "/usr/bin/zirah-video", false, false, {{"zirah-files-previews", true, true}}},
        // Zirah Phone's engine (src/phone): no screen; the network to phones,
        // the phone link's own folder (its socket to the bridge, icons, the
        // iPhone's saved messages), the keyring's socket for the message key
        {"phone", "/usr/libexec/zirah-phone-engine", false, true, {{"zirah-phone", true, true}, {"zirah-keyring", false, false}}},
        // Zirah Weather's fetcher (src/weather): no screen; the network (the firewall
        // lets it reach its three services only); its cache is in the home folder
        {"weather", "/usr/libexec/zirah-weather-fetch", false, true, {}},
        // Zirah Chat (src/chat): the window draws what anyone sent (pictures too), so
        // no network; zirah-chatd's socket (its folder), the opener, spell check
        {"chat", "/usr/bin/zirah-chat", true, false,
         {{"zirah-chat", true, true}, {"zirah-open", false, false}, {"zirah-spell", false, false}}},
        // Zirah Chat's engine, Delta Chat's core (src/chat, started by zirah-chatd):
        // no screen; the network (mail relays, a second device nearby); its folder
        // ~/.local/share/zirah/chat is in the home folder (AppArmor zirah.chat-core
        // keeps it to that); JSON-RPC on its standard input and output
        {"chat-core", "/usr/libexec/zirah/deltachat-rpc-server", false, true, {}},
        // Zirah Dictionary's online part (src/dictionary): one word to Wiktionary;
        // no screen, the network (the firewall lets it reach en.wiktionary.org
        // only), no files of yours: it answers on its standard output
        {"dictionary", "/usr/libexec/zirah-dictionary-fetch", false, true, {}},
        // Control Panel › Wallpaper's online part (src/controlpanel/wallpaperfetch):
        // one file of a picture on the More pictures shelf from zirah.org; no
        // screen, the network (the firewall lets it reach zirah.org only), no
        // files of yours: it answers on its standard output
        {"wallpapers", "/usr/libexec/zirah-wallpaper-fetch", false, true, {}},
        // Windows apps' online part (src/windows/fetch.cpp): the file of Microsoft's a
        // part of Windows comes in (the Visual Basic 6 runtime), after the person
        // pressed Get it on its card; no screen, the network (the firewall lets it
        // reach Microsoft Update's catalog.s.download.windowsupdate.com only), no
        // files of yours: the bytes go out on its standard output
        {"windows-parts", "/usr/libexec/zirah-windows-fetch", false, true, {}},
        // Problem reports' sender (src/problems): one report, a status question or
        // a delete to Zirah's report server; no screen, the network (the firewall
        // lets it reach reports.zirah.org only), no files of yours: the report
        // comes in on its standard input and the answer goes out on its output
        {"problems-send", "/usr/libexec/zirah-problems-send", false, true, {}},
        // Zirah Notes' pictures (src/notes/pictures): a Markdown note's pictures
        // turned into plain pixels. No screen, no files of yours (the bytes come
        // in on stdin); pictures on this computer without the network, pictures
        // on sites the person allowed with it (the firewall names it "Notes")
        {"notes-pictures", "/usr/libexec/zirah-notes-pictures", false, false, {}},
        {"notes-web-pictures", "/usr/libexec/zirah-notes-pictures", false, true, {}},
        // Zirah Office's editor (LibreOffice, started by zirah-office-edit): no
        // network; links go out through zirah-open (asked first), Mail's opened
        // attachments to read, and Zirah AI's one door (zirah-office-ai.socket,
        // which asks the AI service for it). Its copies find each other through
        // its own folder here: their /tmp is shared (LibreOffice's pipe), unlike
        // other apps'
        {"office", "/usr/libexec/zirah-office-edit", true, false,
         {{"zirah-open", false, false}, {"zirah-mail", false, true}, {"zirah-office-ai", false, false}}, true},
        // Exact pages of an office file (LibreOffice without a window): no screen,
        // no network, nothing shown; a copy comes in on stdin, a PDF goes out
        {"office-render", "/usr/libexec/zirah-office-render", false, false, {}},
        // Help from a friend (src/friend): the line to the other computer (the network,
        // nothing else), and the unpacking of the pictures that come from there
        // (nothing at all): bytes in on stdin, out on stdout
        {"friend-line", "/usr/libexec/zirah/zirah-friend-line", false, true, {}},
        {"friend-view", "/usr/libexec/zirah/zirah-friend-view", false, false, {}},
        // Zirah Remote's door (src/remote/line): the network and nothing else; its
        // line to the shell is stdin, and each person's screen comes over it.
        // UDP, and TCP only to take connections on its port (the same line for
        // networks without UDP): a door taken over can't reach this computer's
        // own TCP services, or the network's, or anywhere's. No name lookups:
        // it's given addresses (a relay's by the security service).
        {"remote-line", "/usr/libexec/zirah/zirah-remote-line", false, true, {}, false, 4741, true},
        // The same door with a relay set (the shell picks it then): all of the
        // above, and connect() over TCP to port 443 alone, for the relay's TCP
        // when UDP to it gets nowhere. The security service's firewall rules
        // for the line let it reach the relay's addresses and nothing more:
        // the app firewall's, and the kernel's for the scope the shell starts
        // it in then (the security service's table inet zirah_line), whether OpenSnitch runs or not.
        {"remote-line-relay", "/usr/libexec/zirah/zirah-remote-line", false, true, {}, false, 4741, true, 443},
    };
    return all;
}

const Spec *findSpec(const char *name)
{
    for (const Spec &s : specs())
        if (std::strcmp(s.name, name) == 0) return &s;
    return nullptr;
}

// Covered over for every app: the system bus (the services that let "the person
// at the computer" act without a password), seatd (input and screens), sshd's
// local socket, systemd's credentials service. Without network also the name
// lookup (a name looked up carries data out) and Avahi.
const char *const kHiddenFolders[] = {"/run/dbus", "/run/ssh-unix-local", "/run/pcscd"};
const char *const kHiddenSockets[] = {"/run/seatd.sock", "/run/systemd/io.systemd.Credentials"};
const char *const kHiddenFoldersOffline[] = {"/run/systemd/resolve", "/run/avahi-daemon"};

// ---- Small helpers ----------------------------------------------------------------

[[noreturn]] void fail(const std::string &what, int err = errno)
{
    std::fprintf(stderr, "zirah-seal: %s%s%s\n", what.c_str(), err ? ": " : "", err ? std::strerror(err) : "");
    std::exit(kFailed);
}

bool writeFile(const std::string &path, const std::string &text)
{
    const int fd = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = ::write(fd, text.data(), text.size()) == ssize_t(text.size());
    ::close(fd);
    return ok;
}

bool isDir(const struct stat &st) { return S_ISDIR(st.st_mode); }

// A plain name: no slashes, no dot names
bool plainName(const char *s)
{
    if (!s || !*s || std::strlen(s) > 64 || std::strcmp(s, ".") == 0 || std::strcmp(s, "..") == 0) return false;
    for (const char *p = s; *p; ++p)
        if (!(std::isalnum(static_cast<unsigned char>(*p)) || *p == '-' || *p == '_' || *p == '.')) return false;
    return true;
}

void mkdirOwn(const std::string &path)
{
    if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) fail("can't make " + path);
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0 || !isDir(st) || st.st_uid != ::getuid()) fail(path + " isn't the person's own folder", 0);
}

// The place an entry is shown at in the app's folder: a folder for a folder,
// an empty file for anything else (a socket is bound over it)
void placeholder(const std::string &path, bool dir)
{
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0) {
        if (isDir(st) == dir && !S_ISLNK(st.st_mode)) return;
        // Something else is in the way (left by a copy of the app): put it right
        if (isDir(st)) ::rmdir(path.c_str());
        else ::unlink(path.c_str());
    }
    if (dir) {
        if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) fail("can't make " + path);
        return;
    }
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) fail("can't make " + path);
    ::close(fd);
}

void bind(const std::string &from, const std::string &to, unsigned long extra = 0)
{
    if (::mount(from.c_str(), to.c_str(), nullptr, MS_BIND | extra, nullptr) != 0) fail("can't show " + from + " at " + to);
}

void readOnly(const std::string &path)
{
    // Only the read-only flag changes: the other flags of the place it came
    // from (nosuid, nodev) are locked in a user namespace and must stay
    struct mount_attr attr{};
    attr.attr_set = MOUNT_ATTR_RDONLY;
    if (::syscall(__NR_mount_setattr, AT_FDCWD, path.c_str(), 0, &attr, sizeof attr) != 0) fail("can't make " + path + " read only");
}

void coverFolder(const char *path)
{
    struct stat st{};
    if (::stat(path, &st) != 0 || !isDir(st)) return;   // not on this computer
    if (::mount("zirah-seal", path, "tmpfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=4k,nr_inodes=1,mode=0755") != 0)
        fail(std::string("can't cover ") + path);
}

void coverSocket(const char *path)
{
    struct stat st{};
    if (::lstat(path, &st) != 0 || isDir(st) || S_ISLNK(st.st_mode)) return;
    // A connect() to a character device is refused (ECONNREFUSED)
    bind("/dev/null", path);
}

// ---- Landlock: no abstract sockets or signals across its edge ------------------
// (and for a spec with tcpListenOnly, TCP only to take connections on that
// port, and to connect to tcpConnectOnly's if it has one)

bool landlockScope(int tcpListenOnly, int tcpConnectOnly)
{
    if (tcpConnectOnly > 0 && tcpListenOnly <= 0) return false;   // (a port to connect to is only in the TCP wall)
#ifdef LANDLOCK_SCOPE_SIGNAL
    const long abi = ::syscall(__NR_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
    // A TCP wall the kernel can't make is no wall: not started (ABI 4 is 6.7's)
    if (tcpListenOnly > 0 && abi < 4) {
        std::fprintf(stderr, "zirah-seal: this kernel's Landlock (ABI %ld) can't keep the app's TCP to its own port\n", abi < 0 ? 0 : abi);
        return false;
    }
    if (abi < 6) std::fprintf(stderr, "zirah-seal: this kernel's Landlock (ABI %ld) can't scope abstract sockets and signals\n", abi < 0 ? 0 : abi);
    if (abi < 6 && tcpListenOnly <= 0) return true;   // the namespaces still hold; 6.12 has ABI 6
    landlock_ruleset_attr attr{};
    size_t size = offsetof(landlock_ruleset_attr, scoped);   // (ABI 4 and 5: the network rules alone)
    if (abi >= 6) {
        attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
        size += sizeof attr.scoped;
    }
    // (ABI 4 and later: binding and connecting TCP sockets, by port)
    if (tcpListenOnly > 0) attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
    const int fd = int(::syscall(__NR_landlock_create_ruleset, &attr, size, 0));
    if (fd < 0) return false;
    if (tcpListenOnly > 0) {
        // Binding its one port, and nothing else: no connect() is allowed at
        // all, but to tcpConnectOnly's port when the spec has one. (A
        // connect() binds a port of its own without asking Landlock; a bind()
        // first, even to port 0, is refused.)
        landlock_net_port_attr port{};
        port.allowed_access = LANDLOCK_ACCESS_NET_BIND_TCP;
        port.port = std::uint64_t(tcpListenOnly);
        if (::syscall(__NR_landlock_add_rule, fd, LANDLOCK_RULE_NET_PORT, &port, 0) != 0) {
            ::close(fd);
            return false;
        }
        if (tcpConnectOnly > 0) {
            landlock_net_port_attr to{};
            to.allowed_access = LANDLOCK_ACCESS_NET_CONNECT_TCP;
            to.port = std::uint64_t(tcpConnectOnly);
            if (::syscall(__NR_landlock_add_rule, fd, LANDLOCK_RULE_NET_PORT, &to, 0) != 0) {
                ::close(fd);
                return false;
            }
        }
    }
    // Allowed without no_new_privs: it holds CAP_SYS_ADMIN in its own user
    // namespace. The app keeps the right to change AppArmor profiles at exec
    // (no_new_privs would stop Zirah Reader starting its reader under its own).
    const long rc = ::syscall(__NR_landlock_restrict_self, fd, 0);
    ::close(fd);
    return rc == 0;
#else
    return true;
#endif
}

// ---- seccomp ------------------------------------------------------------------------

struct Program
{
    std::vector<sock_filter> f;
    void stmt(__u16 code, __u32 k) { f.push_back(sock_filter{code, 0, 0, k}); }
    void jump(__u16 code, __u32 k, __u8 jt, __u8 jf) { f.push_back(sock_filter{code, jt, jf, k}); }
    void loadNr() { stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)); }
    void loadArg(int i) { stmt(BPF_LD | BPF_W | BPF_ABS, __u32(offsetof(seccomp_data, args) + 8 * i)); }
    void ret(__u32 v) { stmt(BPF_RET | BPF_K, v); }
    void refuse(int nr, int err = EPERM)
    {
        if (nr < 0) return;
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 1);
        ret(SECCOMP_RET_ERRNO | __u32(err));
    }
    void refuseIfAnyBit(int nr, int arg, __u32 mask)
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, 4);
        loadArg(arg);
        jump(BPF_JMP | BPF_JSET | BPF_K, mask, 0, 1);
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
    // socket(): an inet stream that isn't plain TCP (MPTCP, SCTP), which
    // Landlock's TCP rules don't cover (they're for TCP sockets alone)
    void refuseStreamsButTcp()
    {
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(__NR_socket), 0, 10);
        loadArg(0);
        jump(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 1, 0);
        jump(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 0, 7);
        loadArg(1);
        stmt(BPF_ALU | BPF_AND | BPF_K, 0xf);   // (SOCK_NONBLOCK and SOCK_CLOEXEC aside)
        jump(BPF_JMP | BPF_JEQ | BPF_K, SOCK_STREAM, 0, 4);
        loadArg(2);
        jump(BPF_JMP | BPF_JEQ | BPF_K, 0, 2, 0);
        jump(BPF_JMP | BPF_JEQ | BPF_K, IPPROTO_TCP, 1, 0);
        ret(SECCOMP_RET_ERRNO | EACCES);
        loadNr();
    }
    void refuseIfEqual(int nr, int arg, std::initializer_list<__u32> values)
    {
        const int n = int(values.size());
        jump(BPF_JMP | BPF_JEQ | BPF_K, __u32(nr), 0, __u8(n + 3));
        loadArg(arg);
        int k = 0;
        for (__u32 v : values) {
            jump(BPF_JMP | BPF_JEQ | BPF_K, v, __u8(n - k - 1), k == n - 1 ? 1 : 0);
            ++k;
        }
        ret(SECCOMP_RET_ERRNO | EPERM);
        loadNr();
    }
};

// What the apps never need and a taken-over app would use to undo the walls
// or reach past them. Everything else is allowed (AppArmor still applies).
// tcpWall: the spec's TCP is only to take connections (Landlock), and to
// connect to one port where it has one, so also nothing that opens a TCP
// connection without connect(), which Landlock checks: TCP Fast Open's
// MSG_FASTOPEN, and streams that aren't plain TCP.
std::vector<sock_filter> filter(bool tcpWall)
{
    Program p;
    p.stmt(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
    p.jump(BPF_JMP | BPF_JEQ | BPF_K, SEAL_AUDIT_ARCH, 1, 0);
    p.ret(SECCOMP_RET_KILL_PROCESS);
    p.loadNr();
#if defined(__x86_64__)
    p.jump(BPF_JMP | BPF_JGE | BPF_K, 0x40000000 /* __X32_SYSCALL_BIT */, 0, 1);
    p.ret(SECCOMP_RET_KILL_PROCESS);
#endif
    // Namespaces, mounts and the root: the walls stay as they are
    for (int nr : {__NR_unshare, __NR_setns, __NR_mount, __NR_umount2, __NR_mount_setattr, __NR_move_mount, __NR_open_tree,
                   __NR_open_tree_attr, __NR_fsopen, __NR_fsconfig, __NR_fsmount, __NR_fspick, __NR_pivot_root, __NR_chroot})
        p.refuse(nr);
    // Other processes, the kernel's riskier parts, the machine
    for (int nr : {__NR_ptrace, __NR_process_vm_readv, __NR_process_vm_writev, __NR_kcmp, __NR_pidfd_getfd, __NR_bpf,
                   __NR_perf_event_open, __NR_userfaultfd, __NR_io_uring_setup, __NR_io_uring_enter, __NR_io_uring_register,
                   __NR_keyctl, __NR_add_key, __NR_request_key, __NR_kexec_load, __NR_kexec_file_load, __NR_init_module,
                   __NR_finit_module, __NR_delete_module, __NR_open_by_handle_at, __NR_name_to_handle_at, __NR_syslog, __NR_reboot,
                   __NR_acct, __NR_swapon, __NR_swapoff, __NR_quotactl, __NR_lookup_dcookie, __NR_nfsservctl, __NR_vhangup,
                   __NR_settimeofday, __NR_clock_settime, __NR_clock_adjtime, __NR_adjtimex, __NR_sethostname, __NR_setdomainname})
        p.refuse(nr);
#if defined(__x86_64__)
    for (int nr : {__NR_iopl, __NR_ioperm, __NR_modify_ldt, __NR_uselib, __NR__sysctl})
        p.refuse(nr);
#endif
    // clone3's flags can't be looked at: "not here", so the C library uses clone
    p.refuse(__NR_clone3, ENOSYS);
    p.refuseIfAnyBit(__NR_clone, 0,
                     CLONE_NEWNS | CLONE_NEWCGROUP | CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWUSER | CLONE_NEWPID | CLONE_NEWNET | CLONE_NEWTIME);
    // No typing into a terminal
    p.refuseIfEqual(__NR_ioctl, 1, {TIOCSTI, TIOCLINUX});
    if (tcpWall) {
        p.refuseStreamsButTcp();
        p.refuseIfAnyBit(__NR_sendto, 3, MSG_FASTOPEN);
        p.refuseIfAnyBit(__NR_sendmsg, 2, MSG_FASTOPEN);
        p.refuseIfAnyBit(__NR_sendmmsg, 3, MSG_FASTOPEN);
    }
    p.ret(SECCOMP_RET_ALLOW);
    return p.f;
}

bool seccomp(bool tcpWall)
{
    std::vector<sock_filter> f = filter(tcpWall);
    sock_fprog prog{static_cast<unsigned short>(f.size()), f.data()};
    // Without no_new_privs, as Landlock above (CAP_SYS_ADMIN in its namespace)
    return ::syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog) == 0;
}

#ifdef ZIRAH_SEAL_TESTS
// zirah-seal-tests with no arguments (scripts/dev.sh tests seal): Zirah
// Remote's two specs' TCP walls, tried with zirah-seal-probe in the line's
// place. Each case runs this program again as "SPEC -- PROBE'S ARGS" and
// reads what the probe said.
struct SelfCase
{
    const char *what;
    const char *spec;
    std::vector<const char *> args;
    bool clean;              // the probe finds everything refused and what it needs working
    const char *mustSay;     // a line it must print (or nullptr)
};

int selfTest()
{
    char self[4096] = {0};
    const ssize_t n = ::readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) { std::printf("FAIL: can't tell where this program is\n"); return 1; }
    std::string probe(self, size_t(n));
    probe = probe.substr(0, probe.rfind('/') + 1) + "zirah-seal-probe";
    if (::access(probe.c_str(), X_OK) != 0) { std::printf("FAIL: %s isn't built\n", probe.c_str()); return 1; }
    const std::string run = "/run/user/" + std::to_string(::getuid());
    struct stat st{};
    if (::getuid() == 0 || ::lstat(run.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) {
        std::printf("SKIP (seal) no runtime folder of the person's own (%s): the walls need one\n", run.c_str());
        return 0;
    }
    const std::vector<SelfCase> cases = {
        {"remote-line: no TCP out (443, 22, 80), its own port 4741 only", "remote-line",
         {"--tcp-connect", "443", "--tcp-connect", "22", "--tcp-connect", "80", "--tcp-bind", "4742", "--tcp-may-bind", "4741"}, true, nullptr},
        {"remote-line-relay: TCP out to 443 only (not 22 or 80, not Fast Open or MPTCP to 443), its own port 4741 only",
         "remote-line-relay",
         {"--tcp-may-connect", "443", "--tcp-connect", "22", "--tcp-connect", "80", "--tcp-bind", "4742", "--tcp-may-bind", "4741"}, true, nullptr},
        {"remote-line refuses what remote-line-relay lets through (the check can fail)", "remote-line",
         {"--tcp-may-connect", "443"}, false, "BROKEN   a TCP connection to port 443"},
    };
    int failed = 0;
    for (const SelfCase &c : cases) {
        int out[2];
        if (::pipe2(out, O_CLOEXEC) != 0) { std::printf("FAIL: no pipe\n"); return 1; }
        const pid_t pid = ::fork();
        if (pid < 0) { std::printf("FAIL: can't fork\n"); return 1; }
        if (pid == 0) {
            ::dup2(out[1], 1);
            ::dup2(out[1], 2);
            ::setenv("ZIRAH_SEAL_TEST_PROGRAM", probe.c_str(), 1);
            std::vector<char *> argv{self, const_cast<char *>(c.spec), const_cast<char *>("--")};
            for (const char *a : c.args) argv.push_back(const_cast<char *>(a));
            argv.push_back(nullptr);
            ::execv(self, argv.data());
            ::_exit(127);
        }
        ::close(out[1]);
        std::string said;
        char buf[4096];
        for (ssize_t r; (r = ::read(out[0], buf, sizeof buf)) > 0;) said.append(buf, size_t(r));
        ::close(out[0]);
        int status = 0;
        ::waitpid(pid, &status, 0);
        const bool exited = WIFEXITED(status);
        const int code = exited ? WEXITSTATUS(status) : -1;
        const bool ok = exited && (c.clean ? code == 0 : code == 1) && (!c.mustSay || said.find(c.mustSay) != std::string::npos);
        std::printf("%s: %s (exit %d)\n", ok ? "PASS" : "FAIL", c.what, code);
        if (!ok) {
            ++failed;
            std::printf("%s", said.c_str());
        }
    }
    std::printf("%d of %zu failed\n", failed, cases.size());
    return failed ? 1 : 0;
}
#endif

int usage()
{
    std::fprintf(stderr, "usage: zirah-seal SPEC -- ARGS…   (SPEC:");
    for (const Spec &s : specs()) std::fprintf(stderr, " %s", s.name);
    std::fprintf(stderr, ")\n");
    return 2;
}
}

int main(int argc, char *argv[])
{
#ifdef ZIRAH_SEAL_TESTS
    if (argc == 1) return selfTest();
#endif
    if (argc < 3 || std::strcmp(argv[2], "--") != 0) return usage();
    const Spec *spec = findSpec(argv[1]);
    if (!spec) return usage();

    // Nothing the caller left open goes in (a bus connection, another app's socket)
    ::close_range(3, ~0U, 0);

    const uid_t uid = ::getuid();
    const gid_t gid = ::getgid();
    if (uid == 0) fail("not for root", 0);
    const std::string run = "/run/user/" + std::to_string(uid);
    struct stat st{};
    if (::lstat(run.c_str(), &st) != 0 || !isDir(st) || st.st_uid != uid) fail(run + " isn't the person's runtime folder", 0);

    // ---- The app's folder and what it may see, before anything is hidden --------
    const std::string apps = run + "/zirah-apps";
    const std::string own = apps + '/' + spec->name;
    mkdirOwn(apps);
    mkdirOwn(own);
    if (spec->sharedTmp) mkdirOwn(own + "/.tmp");
    struct Bind
    {
        std::string from, to;
        bool writable;
    };
    std::vector<Bind> binds;
    if (spec->screen) {
        // (None for runs without a screen: self-tests, previews over SSH)
        const char *display = std::getenv("WAYLAND_DISPLAY");
        if (display && *display && !plainName(display)) fail("WAYLAND_DISPLAY isn't a plain name", 0);
        const std::string from = run + '/' + (display && *display ? display : "wayland-0");
        if (::lstat(from.c_str(), &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == uid) {
            const std::string to = own + from.substr(run.size());
            placeholder(to, false);
            binds.push_back({from, to, true});
        }
    }
    for (const Shown &e : spec->shown) {
        const std::string from = run + '/' + e.name;
        if (e.make) mkdirOwn(from);
        if (::lstat(from.c_str(), &st) != 0 || S_ISLNK(st.st_mode)) continue;   // not here (yet): nothing to show
        if (st.st_uid != uid) continue;
        placeholder(own + '/' + e.name, isDir(st));
        binds.push_back({from, own + '/' + e.name, e.writable});
    }

    // ---- Namespaces --------------------------------------------------------------
    // IPC too: System V shared memory and message queues of other programs (X11's
    // shared pictures, say) aren't the app's to attach to
    int flags = CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWIPC;
    if (!spec->network) flags |= CLONE_NEWNET;
    if (::unshare(flags) != 0) fail("can't make the app's namespaces");
    if (!writeFile("/proc/self/setgroups", "deny") || !writeFile("/proc/self/uid_map", std::to_string(uid) + ' ' + std::to_string(uid) + " 1")
        || !writeFile("/proc/self/gid_map", std::to_string(gid) + ' ' + std::to_string(gid) + " 1"))
        fail("can't map the person's number");
    // Nothing done here reaches the rest of the system, and nothing from there arrives
    if (::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0) fail("can't make the mounts private");

    for (const Bind &b : binds) {
        bind(b.from, b.to);
        if (!b.writable) readOnly(b.to);
    }
    // The app's folder, with what it may see, becomes its /run/user/<uid>
    bind(own, run, MS_REC);
    // Its own /tmp (others' sockets live in the shared one: X11, tmux, ssh agents)
    // (shared: the copies' own .tmp, now at the app's /run/user/<uid>/.tmp, on the runtime folder's tmpfs)
    if (spec->sharedTmp) bind(run + "/.tmp", "/tmp");
    else if (::mount("zirah-seal", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=0700") != 0) fail("can't make the app's /tmp");
    for (const char *f : kHiddenFolders) coverFolder(f);
    for (const char *s : kHiddenSockets) coverSocket(s);
    if (!spec->network || spec->noNames)
        for (const char *f : kHiddenFoldersOffline) coverFolder(f);

    if (!landlockScope(spec->tcpListenOnly, spec->tcpConnectOnly)) fail("Landlock refused the app's scope");
    if (!seccomp(spec->tcpListenOnly > 0)) fail("seccomp refused the app's filter");

    // ---- Start the app -----------------------------------------------------------
    ::unsetenv("DBUS_SESSION_BUS_ADDRESS");   // there's no bus in here
    if (!spec->screen) ::unsetenv("WAYLAND_DISPLAY");
    ::setenv("ZIRAH_SEALED", spec->name, 1);
#ifdef ZIRAH_SEAL_TESTS
    // (zirah-seal-tests only, never installed: a spec's walls around another
    // program, zirah-seal-probe, where the spec's own isn't installed)
    const char *instead = std::getenv("ZIRAH_SEAL_TEST_PROGRAM");
    const char *program = instead && *instead ? instead : spec->program;
#else
    const char *program = spec->program;
#endif
    std::vector<char *> args;
    args.push_back(const_cast<char *>(program));
    for (int i = 3; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    ::execv(program, args.data());
    fail(std::string("can't start ") + program);
}
