// zirah-settings-helper: the few system-wide settings the Control Panel's
// everyday pages change, run through pkexec (polkit decides who may):
//
//   zirah-settings-helper locale NAME       make a region's or language's formats (en_GB.UTF-8)
//   zirah-settings-helper camera on|off     let apps use built-in and USB cameras (UVC, and laptops' Intel IPU6/IPU7), or not
//   zirah-settings-helper recovery          start in recovery mode at the next start, once
//   zirah-settings-helper keyboard LAYOUT [VARIANT]
//                                            the keyboard at start-up (unlocking the disk) and on the
//                                            login screen: an XKB layout (de) and variant (nodeadkeys)
//   zirah-settings-helper report            what an update or a start-up problem looks like, as text
//                                            on standard output, with names and addresses left out
//   zirah-settings-helper system-locale LANGUAGE [FORMATS]
//                                            the computer's language (de_DE) and formats, for the login
//                                            screen and new accounts (Welcome; made already)
//
// Language & Region asks for "locale" when you pick a region or a language
// this computer doesn't have yet (sealed Zirah has them all made, its /usr is
// read-only: then there's nothing to do); Privacy for "camera"; Updates &
// Recovery for "recovery" (after an administrator's password), then restarts,
// and for "report" (an administrator's password: it reads the system's log);
// Welcome and Control Panel › Keyboard for "keyboard".
#include "helperutil.h"

#include <dirent.h>
#include <sys/utsname.h>

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <map>
#include <regex>
#include <set>

using namespace helper;

namespace {
constexpr const char *kCameraOff = "/etc/modprobe.d/zirah-camera-off.conf";
constexpr const char *kRecoveryFlag = "/var/lib/zirah/recovery-next";

bool supported(const std::string &name)
{
    // /usr/share/i18n/SUPPORTED: "en_GB.UTF-8 UTF-8" per line; Zirah's own
    // (Urdu, Pakistan's Pashto) in /usr/share/zirah/SUPPORTED
    const std::string s = readFile("/usr/share/i18n/SUPPORTED", 1 << 20) + "\n" + readFile("/usr/share/zirah/SUPPORTED", 1 << 16);
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) nl = s.size();
        const std::string line = s.substr(pos, nl - pos);
        pos = nl + 1;
        if (line == name + " UTF-8") return true;
    }
    return false;
}

int locale(const std::string &name)
{
    static const std::regex shape("^[a-z]{2,3}(_[A-Z]{2})?(@[a-z]+)?\\.UTF-8$");
    if (!std::regex_match(name, shape) || !supported(name)) return refuse("Zirah doesn’t know the formats “" + name + "”.", 2);
    // Made already (sealed Zirah comes with every one made: its /usr is read-only)
    {
        std::string want = name;
        want.replace(want.find(".UTF-8"), 6, ".utf8");
        const Result have = run({"/usr/bin/locale", "-a"});
        size_t pos = 0;
        while (have.status == 0 && pos < have.out.size()) {
            size_t nl = have.out.find('\n', pos);
            if (nl == std::string::npos) nl = have.out.size();
            if (have.out.compare(pos, nl - pos, want) == 0) return 0;
            pos = nl + 1;
        }
    }
    // /etc/locale.gen lists what locale-gen makes; switch the line on, or add it
    std::string gen = readFile("/etc/locale.gen", 1 << 20);
    const std::string want = name + " UTF-8";
    bool found = false;
    std::string out;
    size_t pos = 0;
    while (pos < gen.size()) {
        size_t nl = gen.find('\n', pos);
        if (nl == std::string::npos) nl = gen.size();
        std::string line = gen.substr(pos, nl - pos);
        pos = nl + 1;
        std::string bare = line;
        while (!bare.empty() && (bare[0] == '#' || bare[0] == ' ')) bare.erase(0, 1);
        if (bare == want) { line = want; found = true; }
        out += line + "\n";
    }
    if (!found) out += want + "\n";
    if (out != gen && !writeFile("/etc/locale.gen", out)) return refuse("The list of formats couldn’t be written.", 4);
    // Only the new one is made; the others stay as they are
    const Result r = run({"/usr/sbin/locale-gen", "--keep-existing"});
    if (r.status != 0) return refuse("The formats couldn’t be made: " + trim(r.out), 4);
    return 0;
}

int camera(bool on)
{
    // USB and older built-in cameras (UVC), and the cameras built into newer laptops
    // (Intel's IPU6 and IPU7, which libcamera reads): their drivers
    static const std::vector<std::string> drivers{"uvcvideo", "intel_ipu6_isys", "intel_ipu6", "intel_ipu7_isys", "intel_ipu7"};
    if (on) {
        if (unlink(kCameraOff) != 0 && errno != ENOENT) return refuse("The camera setting couldn’t be changed.", 4);
        run({"/usr/sbin/modprobe", "uvcvideo"});
        run({"/usr/sbin/modprobe", "intel_ipu6_isys"});
        run({"/usr/sbin/modprobe", "intel_ipu7_isys"});
        return 0;
    }
    std::string conf = "# Control Panel › Privacy: the camera is off for every app.\n"
                       "# Built-in and USB cameras stay unused until it's turned back on.\n";
    for (const std::string &d : drivers) conf += "install " + d + " /bin/false\n";
    if (!writeFile(kCameraOff, conf))
        return refuse("The camera setting couldn’t be changed.", 4);
    // Off now too, unless an app has the camera open right now
    bool busy = false;
    for (const std::string &d : drivers) {
        const Result r = run({"/usr/sbin/modprobe", "-r", d});
        if (r.status != 0 && r.out.find("in use") != std::string::npos) busy = true;
    }
    if (busy)
        return refuse("An app is using the camera now. It’s off for every app from the moment that app lets go of it, or after a restart.", 0);
    return 0;
}

int recovery()
{
    mkdir("/var/lib/zirah", 0755);
    if (!writeFile(kRecoveryFlag, "Control Panel › Updates & Recovery: start in recovery mode once\n", 0600))
        return refuse("Recovery mode couldn’t be set up.", 4);
    return 0;
}
// ---- the keyboard at start-up and on the login screen ------------------------------------

// A file on the FAT start-up partition, whole or not at all (FAT has no
// permissions to set, so not writeFile)
bool writeFat(const std::string &path, const std::string &data)
{
    const std::string tmp = path + ".new";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (fd < 0) return false;
    bool ok = write(fd, data.data(), data.size()) == ssize_t(data.size());
    ok = fsync(fd) == 0 && ok;
    close(fd);
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

// The keyboard the start-up screen types with (the PIN, the start-up
// password, the recovery key), on sealed Zirah installed on a disk: a plain
// file beside the start files, where Install Zirah's mark is
// (/loader/zirah/keyboard), which the initrd reads as data
// (zirah-start-files) and zirah-keyboard.service there tells the start-up
// screen (Plymouth's XKBLAYOUT). Not a systemd credential any more: those
// are measured into PCR 12, which the disk's chip slot binds, so a keyboard
// change would lock the disk. The initrd's own keyboard is the US one, so for
// that no file. Not on the stick (no mark: its disk isn't encrypted, nothing
// is asked). "" if done or nothing to do, else why not.
std::string startupKeyboard(const std::string &layout, const std::string &variant)
{
    const Result where = run({"/usr/bin/bootctl", "--print-boot-path"});
    const std::string boot = trim(where.out);
    if (where.status != 0 || boot.empty() || boot[0] != '/' || boot.find('\n') != std::string::npos) return {};
    // An older Zirah's credential goes (it would change PCR 12)
    unlink((boot + "/loader/credentials/zirah.keyboard.cred").c_str());
    const std::string dir = boot + "/loader/zirah";
    if (access((dir + "/installed").c_str(), F_OK) != 0) return {};
    const std::string file = dir + "/keyboard";
    if (layout == "us" && variant.empty()) {
        if (unlink(file.c_str()) != 0 && errno != ENOENT) return "The start-up screen’s keyboard couldn’t be set.";
        return {};
    }
    if (!writeFat(file, "layout=" + layout + "\nvariant=" + variant + "\n")) return "The start-up screen’s keyboard couldn’t be set.";
    return {};
}

// A "KEY=value" file with some keys set anew (the others kept, in order)
std::string withKeys(const std::string &old, const std::vector<std::pair<std::string, std::string>> &keys)
{
    std::string out;
    std::set<std::string> done;
    size_t pos = 0;
    while (pos < old.size()) {
        size_t nl = old.find('\n', pos);
        if (nl == std::string::npos) nl = old.size();
        const std::string line = old.substr(pos, nl - pos);
        pos = nl + 1;
        bool replaced = false;
        for (const auto &[k, v] : keys)
            if (line.rfind(k + "=", 0) == 0) {
                if (!done.count(k)) out += k + "=" + v + "\n";
                done.insert(k);
                replaced = true;
            }
        if (!replaced && !line.empty()) out += line + "\n";
    }
    for (const auto &[k, v] : keys)
        if (!done.count(k)) out += k + "=" + v + "\n";
    return out;
}

int keyboard(const std::string &layout, const std::string &variant)
{
    static const std::regex layoutShape("^[a-z]{2,8}$"), variantShape("^[A-Za-z0-9_-]{0,32}$");
    if (!std::regex_match(layout, layoutShape) || !std::regex_match(variant, variantShape)
        || access(("/usr/share/X11/xkb/symbols/" + layout).c_str(), R_OK) != 0)
        return refuse("Zirah doesn’t know that keyboard.", 2);
    // The login screen's: /etc/default/keyboard (Debian's; /etc/vconsole.conf
    // points at it), which zirah-greeter-session and localed read. Written
    // here: Debian's systemd lets nobody change it through localed, not even
    // root (systemd-localed-read-only.conf; localectl set-x11-keymap said
    // "Access denied", seen 3 Dec 2026).
    std::string old = readFile("/etc/default/keyboard", 65536);
    if (old.empty()) old = "XKBMODEL=\"pc105\"\nXKBOPTIONS=\"\"\nBACKSPACE=\"guess\"\n";
    mkdir("/etc/default", 0755);
    if (!writeFile("/etc/default/keyboard", withKeys(old, {{"XKBLAYOUT", "\"" + layout + "\""}, {"XKBVARIANT", "\"" + variant + "\""}})))
        return refuse("The login screen’s keyboard wasn’t set.", 4);
    const std::string why = startupKeyboard(layout, variant);
    if (!why.empty()) return refuse(why, 4);
    return 0;
}

// ---- the computer's language ----------------------------------------------------------------

// The language (and formats) of the login screen and of new accounts,
// /etc/locale.conf (/etc/default/locale points at it). localectl set-locale
// can't: Debian's systemd lets nobody change it through localed.
int systemLocale(const std::string &language, const std::string &formats)
{
    static const std::regex shape("^[a-z]{2,3}_[A-Z]{2}$");
    if (!std::regex_match(language, shape) || (!formats.empty() && !std::regex_match(formats, shape)))
        return refuse("Zirah doesn’t know that language.", 2);
    const Result have = run({"/usr/bin/locale", "-a"});
    auto made = [&have](const std::string &code) { return have.out.find(code + ".utf8\n") != std::string::npos; };
    if (!made(language) || (!formats.empty() && !made(formats))) return refuse("That language isn’t made on this computer.", 3);
    std::vector<std::pair<std::string, std::string>> keys{{"LANG", language + ".UTF-8"}};
    for (const char *lc : {"LC_TIME", "LC_NUMERIC", "LC_MONETARY", "LC_MEASUREMENT", "LC_PAPER"})
        keys.emplace_back(lc, formats.empty() || formats == language ? language + ".UTF-8" : formats + ".UTF-8");
    if (!writeFile("/etc/locale.conf", withKeys(readFile("/etc/locale.conf", 65536), keys)))
        return refuse("The computer’s language wasn’t set.", 4);
    return 0;
}

// ---- "Save a report" ---------------------------------------------------------------------
// What Updates & Recovery saves when an update or a start goes wrong: the
// version and how it started (the tries, going back), the updates, how the
// disk is locked and the security chip's state, and the errors of this start
// and the one before. No files, and nothing that names someone: accounts and
// their names, the computer's name, networks, addresses, serial numbers and
// home folders are replaced by [person], [computer], [network], [address]...
// The person saves it where they like; nothing is sent anywhere.

struct Redactor
{
    std::vector<std::pair<std::string, std::string>> words;   // exact words, and what replaces them
    void add(const std::string &w, const char *as)
    {
        // Not Zirah's own name (the development account is "Zirah Developer")
        std::string lower = w;
        for (char &c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (lower == "zirah") return;
        if (w.size() >= 3 && w.find_first_not_of(" \t") != std::string::npos) words.emplace_back(w, as);
    }
    static bool wordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || (c & 0x80); }
    std::string apply(std::string s) const
    {
        static const std::regex homes("(/home|/run/media|/media|/var/home)/[^/\\s:'\"]+");
        static const std::regex mac("\\b([0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}\\b");
        static const std::regex ipv4("\\b(25[0-5]|2[0-4][0-9]|1?[0-9]?[0-9])(\\.(25[0-5]|2[0-4][0-9]|1?[0-9]?[0-9])){3}\\b");
        static const std::regex ipv6("\\b(([0-9A-Fa-f]{1,4}:){7}[0-9A-Fa-f]{1,4}|([0-9A-Fa-f]{1,4}:){1,7}:([0-9A-Fa-f]{1,4}(:[0-9A-Fa-f]{1,4}){0,6})?)");
        static const std::regex mail("[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,}");
        static const std::regex serial("((?:[Ss]erial[ _]?[Nn]umber|[Ss]erial|SerialNumber|ID_SERIAL(?:_SHORT)?)[=: ]+)\\S+");
        static const std::regex ssid("((?:SSID|ssid)[=: ]+)(\"[^\"]*\"|'[^']*'|\\S+)");
        s = std::regex_replace(s, homes, "$1/[person]");
        s = std::regex_replace(s, mail, "[email]");
        s = std::regex_replace(s, mac, "[mac]");
        s = std::regex_replace(s, ipv6, "[address]");
        s = std::regex_replace(s, ipv4, "[address]");
        s = std::regex_replace(s, serial, "$1[serial]");
        s = std::regex_replace(s, ssid, "$1[network]");
        // Names, as whole words (an account called "dev" stays in /dev/)
        for (const auto &[w, as] : words) {
            size_t at = 0;
            while ((at = s.find(w, at)) != std::string::npos) {
                const size_t end = at + w.size();
                const bool startOk = at == 0 || (!wordChar(s[at - 1]) && s[at - 1] != '/');
                const bool endOk = end >= s.size() || (!wordChar(s[end]) && s[end] != '/');
                if (startOk && endOk) { s.replace(at, w.size(), as); at += as.size(); }
                else at = end;
            }
        }
        return s;
    }
};

Redactor personal()
{
    Redactor r;
    setpwent();
    while (const passwd *pw = getpwent()) {
        if (pw->pw_uid < 1000 || pw->pw_uid >= 60000) continue;
        const std::string full = pw->pw_gecos ? std::string(pw->pw_gecos).substr(0, std::string(pw->pw_gecos).find(',')) : "";
        r.add(full, "[person]");
        size_t pos = 0;
        while (pos < full.size()) {   // and each of its words
            size_t sp = full.find(' ', pos);
            if (sp == std::string::npos) sp = full.size();
            r.add(full.substr(pos, sp - pos), "[person]");
            pos = sp + 1;
        }
        r.add(pw->pw_name, "[person]");
    }
    endpwent();
    char host[256] = {};
    if (gethostname(host, sizeof host - 1) == 0 && std::string(host) != "zirah" && std::string(host) != "localhost") r.add(host, "[computer]");
    const std::string info = readFile("/etc/machine-info", 8192);
    if (const size_t at = info.find("PRETTY_HOSTNAME="); at != std::string::npos) {
        std::string v = info.substr(at + 16, info.find('\n', at) - at - 16);
        if (v.size() >= 2 && (v[0] == '"' || v[0] == '\'')) v = v.substr(1, v.size() - 2);
        r.add(v, "[computer]");
    }
    // Wi-Fi networks iwd knows (file names; "=" and hex for unusual names)
    if (DIR *d = opendir("/var/lib/iwd")) {
        while (const dirent *e = readdir(d)) {
            std::string n = e->d_name;
            const size_t dot = n.rfind('.');
            if (dot == std::string::npos || n[0] == '.') continue;
            n = n.substr(0, dot);
            if (!n.empty() && n[0] == '=') {
                std::string decoded;
                for (size_t i = 1; i + 1 < n.size(); i += 2) decoded += char(std::strtol(n.substr(i, 2).c_str(), nullptr, 16));
                n = decoded;
            }
            r.add(n, "[network]");
        }
        closedir(d);
    }
    // Bluetooth devices' names
    if (DIR *a = opendir("/var/lib/bluetooth")) {
        while (const dirent *e = readdir(a)) {
            if (e->d_name[0] == '.') continue;
            const std::string adapter = std::string("/var/lib/bluetooth/") + e->d_name;
            if (DIR *b = opendir(adapter.c_str())) {
                while (const dirent *f = readdir(b)) {
                    if (f->d_name[0] == '.') continue;
                    const std::string text = readFile(adapter + "/" + f->d_name + "/info", 65536);
                    if (const size_t at = text.find("\nName="); at != std::string::npos)
                        r.add(text.substr(at + 6, text.find('\n', at + 6) - at - 6), "[device]");
                }
                closedir(b);
            }
        }
        closedir(a);
    }
    // Longest first, so "Alex Lee" goes before "Alex"
    std::sort(r.words.begin(), r.words.end(), [](const auto &x, const auto &y) { return x.first.size() > y.first.size(); });
    return r;
}

// The last `lines` lines of a command's output
std::string tailOf(const std::string &text, size_t lines)
{
    size_t n = 0, at = text.size();
    while (at > 0 && n <= lines) {
        at = text.rfind('\n', at - 1);
        if (at == std::string::npos) return text;
        ++n;
    }
    return n > lines ? text.substr(at + 1) : text;
}

// A UEFI variable's value (after its 4 bytes of attributes)
std::string efiVariable(const std::string &name)
{
    const std::string v = readFile("/sys/firmware/efi/efivars/" + name, 4096);
    return v.size() > 4 ? v.substr(4) : std::string();
}
std::string utf16(const std::string &v)
{
    std::string out;
    for (size_t i = 0; i + 1 < v.size(); i += 2) {
        if (!v[i] && !v[i + 1]) break;
        out += (v[i + 1] == 0 && v[i] > 0) ? v[i] : '?';
    }
    return out;
}

// The security chip's dictionary-attack state, asked directly (TPM2_GetCapability
// of the TPM_PT_PERMANENT..TPM_PT_LOCKOUT_RECOVERY properties): too many wrong
// PINs lock it for a while (in lockout it refuses even the right PIN)
std::string chipState()
{
    if (trim(readFile("/sys/class/tpm/tpm0/tpm_version_major", 64)) != "2") return "No security chip (TPM 2.0) found.\n";
    const int fd = open(access("/dev/tpmrm0", F_OK) == 0 ? "/dev/tpmrm0" : "/dev/tpm0", O_RDWR | O_CLOEXEC);
    if (fd < 0) return "TPM 2.0 present; its state couldn’t be read (" + std::string(std::strerror(errno)) + ").\n";
    const unsigned char cmd[] = {0x80, 0x01, 0, 0, 0, 22, 0, 0, 0x01, 0x7A, 0, 0, 0, 6, 0, 0, 0x02, 0x00, 0, 0, 0, 0x20};
    unsigned char resp[1024];
    ssize_t n = -1;
    if (write(fd, cmd, sizeof cmd) == ssize_t(sizeof cmd)) n = read(fd, resp, sizeof resp);
    close(fd);
    auto u32 = [&resp](size_t at) { return (uint32_t(resp[at]) << 24) | (uint32_t(resp[at + 1]) << 16) | (uint32_t(resp[at + 2]) << 8) | resp[at + 3]; };
    if (n < 19 || u32(6) != 0) return "TPM 2.0 present; its state couldn’t be read.\n";
    std::map<uint32_t, uint32_t> props;
    const uint32_t count = u32(15);
    for (uint32_t i = 0; i < count && 19 + i * 8 + 8 <= size_t(n); ++i) props[u32(19 + i * 8)] = u32(19 + i * 8 + 4);
    const uint32_t permanent = props[0x200];
    std::string s = "TPM 2.0 present.\n";
    s += std::string("Locked out after too many wrong PINs: ") + ((permanent & (1u << 9)) ? "yes" : "no") + "\n";
    if (props.count(0x20E)) s += "Wrong tries counted now: " + std::to_string(props[0x20E]) + " of " + std::to_string(props[0x20F]) + "\n";
    if (props.count(0x210)) s += "One try forgotten every " + std::to_string(props[0x210]) + " s; lockout ends after " + std::to_string(props[0x211]) + " s\n";
    return s;
}

int report()
{
    const Redactor redact = personal();
    std::string out;
    auto section = [&out](const std::string &title) { out += "\n== " + title + " ==\n"; };
    auto cmd = [&out, &redact](const std::vector<std::string> &argv, size_t lines = 200) {
        const Result r = run(argv);
        std::string text = r.out.empty() ? std::string("(nothing)\n") : tailOf(r.out, lines);
        if (!text.empty() && text.back() != '\n') text += '\n';
        out += "$ " + argv[0].substr(argv[0].rfind('/') + 1);
        for (size_t i = 1; i < argv.size(); ++i) out += " " + argv[i];
        out += "\n" + redact.apply(text);
    };

    const std::time_t now = std::time(nullptr);
    char when[64];
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M UTC", std::gmtime(&now));
    out += std::string("Zirah report, ") + when + "\n";
    out += "Made by Control Panel › Updates & Recovery. Names, addresses and files are left out; nothing was sent.\n";

    section("Zirah");
    const std::string os = readFile("/usr/lib/os-release", 8192);
    for (const char *key : {"PRETTY_NAME=", "IMAGE_VERSION=", "VERSION_ID="}) {
        const size_t at = os.find(std::string("\n") + key) != std::string::npos ? os.find(std::string("\n") + key) + 1 : (os.rfind(key, 0) == 0 ? 0 : std::string::npos);
        if (at != std::string::npos) out += os.substr(at, os.find('\n', at) - at) + "\n";
    }
    utsname u{};
    if (uname(&u) == 0) out += std::string("Kernel: ") + u.release + " (" + u.machine + ")\n";
    const std::string cmdline = trim(readFile("/proc/cmdline", 8192));
    out += std::string("Sealed (verified /usr): ") + (cmdline.find("usrhash=") != std::string::npos ? "yes" : "no") + "\n";
    out += "Up for: " + std::to_string(std::atol(readFile("/proc/uptime", 64).c_str()) / 60) + " min\n";
    const std::string entry = utf16(efiVariable("LoaderEntrySelected-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f"));
    if (!entry.empty()) out += "Started from: " + entry + "\n";
    const std::string tries = utf16(efiVariable("LoaderBootCountPath-4a67b082-0a4c-41cf-b6c7-440b29bb8c4f"));
    out += "On trial (counted tries): " + (tries.empty() ? std::string("no") : tries) + "\n";
    const std::string sb = efiVariable("SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c");
    out += std::string("Secure Boot: ") + (sb.empty() ? "not known (no UEFI variable)" : sb[0] == 1 ? "on" : "off") + "\n";

    section("Start-ups (the last ten)");
    cmd({"/usr/bin/journalctl", "--list-boots", "--no-pager", "--quiet"}, 10);
    cmd({"/usr/bin/bootctl", "list", "--no-pager"}, 80);

    section("Updates");
    cmd({"/usr/bin/busctl", "call", "--timeout=10", "org.zirah.Updates", "/org/zirah/Updates", "org.zirah.Updates1", "Status"}, 60);
    // With add-ons merged, /usr is systemd-sysext's overlay, and sysupdate
    // can't find the disk under it ("Failed to find whole disk device for
    // partition backing file system": the Acer's report, 16 Dec 2026, though
    // its updates were fine). As zirah-updated does (Updates::setSysupdate):
    // in a mount namespace of its own, with every overlay taken off /usr
    // there. Two are stacked when an add-on joined after the caller started
    // (src/updated/usrsets.h); lifting only the top one left the other, and
    // the same message (tried in the build VM, 31 Dec 2026).
    int overlays = 0;
    {
        const std::string mi = readFile("/proc/self/mountinfo", 1 << 22);
        size_t start = 0;
        while (start < mi.size()) {
            size_t nl = mi.find('\n', start);
            if (nl == std::string::npos) nl = mi.size();
            const std::string line = mi.substr(start, nl - start);
            start = nl + 1;
            // ID PARENT MAJ:MIN ROOT MOUNTPOINT ... - FSTYPE SOURCE OPTIONS
            std::vector<std::string> f;
            for (size_t p = 0; p < line.size(); ) {
                size_t sp = line.find(' ', p);
                if (sp == std::string::npos) sp = line.size();
                f.push_back(line.substr(p, sp - p));
                p = sp + 1;
            }
            const auto dash = std::find(f.begin(), f.end(), "-");
            if (f.size() > 4 && f[4] == "/usr" && dash != f.end() && dash + 1 != f.end())
                overlays += *(dash + 1) == "overlay";
        }
    }
    if (overlays > 0) {
        std::string lift;
        for (int i = 0; i < overlays; ++i) lift += "umount -l /usr && ";
        const Result r = run({"/usr/bin/unshare", "--mount", "--propagation", "slave", "/bin/sh", "-c",
                              lift + "exec /usr/lib/systemd/systemd-sysupdate --offline --no-pager list"});
        std::string text = r.out.empty() ? std::string("(nothing)\n") : tailOf(r.out, 40);
        if (!text.empty() && text.back() != '\n') text += '\n';
        out += "$ systemd-sysupdate --offline --no-pager list   (/usr without its add-ons, as updates see it)\n" + redact.apply(text);
    } else {
        cmd({"/usr/lib/systemd/systemd-sysupdate", "--offline", "--no-pager", "list"}, 40);
    }
    cmd({"/usr/bin/journalctl", "--boot=0", "--no-pager", "--quiet", "--output=short-monotonic", "--priority=warning",
         "--unit=zirah-updated.service", "--unit=zirah-boot-check.service", "--unit=systemd-bless-boot.service",
         "--unit=zirah-boot-files.service", "--unit=systemd-sysupdate.service"}, 80);

    section("Disk and security chip");
    cmd({"/usr/libexec/zirah/zirah-disk-helper", "status"}, 5);
    cmd({"/usr/bin/lsblk", "--output=NAME,SIZE,TYPE,FSTYPE,PARTLABEL,RO", "--nodeps", "--exclude=7"}, 20);
    cmd({"/usr/bin/lsblk", "--output=NAME,SIZE,TYPE,FSTYPE,PARTLABEL", "--exclude=7,11"}, 60);
    out += chipState();
    cmd({"/usr/bin/journalctl", "--boot=0", "--no-pager", "--quiet", "--output=short-monotonic",
         "_SYSTEMD_UNIT=systemd-cryptsetup@root.service"}, 40);

    section("What failed at this start");
    cmd({"/usr/bin/systemctl", "--failed", "--no-legend", "--plain", "--no-pager"}, 40);
    cmd({"/usr/bin/journalctl", "--boot=0", "--system", "--no-pager", "--quiet", "--output=short-monotonic", "--priority=err"}, 150);
    section("Errors at the start before");
    cmd({"/usr/bin/journalctl", "--boot=-1", "--system", "--no-pager", "--quiet", "--output=short-monotonic", "--priority=err"}, 100);

    std::fwrite(out.data(), 1, out.size(), stdout);
    return 0;
}
}   // namespace

int main(int argc, char **argv)
{
    std::vector<std::string> a(argv + 1, argv + argc);
    if (geteuid() != 0) return refuse("This helper runs only through pkexec.", 2);
    if (a.size() == 2 && a[0] == "locale") return locale(a[1]);
    if (a.size() == 2 && a[0] == "camera" && (a[1] == "on" || a[1] == "off")) return camera(a[1] == "on");
    if (a.size() == 1 && a[0] == "recovery") return recovery();
    if ((a.size() == 2 || a.size() == 3) && a[0] == "keyboard") return keyboard(a[1], a.size() == 3 ? a[2] : std::string());
    if (a.size() == 1 && a[0] == "report") return report();
    if ((a.size() == 2 || a.size() == 3) && a[0] == "system-locale") return systemLocale(a[1], a.size() == 3 ? a[2] : std::string());
    return refuse("usage: zirah-settings-helper locale NAME | camera on|off | recovery | keyboard LAYOUT [VARIANT] | report | system-locale LANGUAGE [FORMATS]", 2);
}
