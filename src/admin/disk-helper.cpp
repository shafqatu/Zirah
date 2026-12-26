// zirah-disk-helper: the key that unlocks the encrypted data partition (/,
// with /etc's changes, /var and /home) on a disk Install Zirah set up. Its
// first start made the partition (LUKS2, the initrd's zirah-data-partition):
// sealed to the security chip (TPM 2.0) under Zirah's signed PCR 11 policy,
// or, on a computer without a chip, with an empty key until a start-up
// password replaces it. This adds the PIN, the start-up password and the
// recovery key, with systemd-cryptenroll. Root only: Welcome at the first
// start (through zirah-welcome-helper), Control Panel through pkexec
// (polkit actions org.zirah.disk.*: an administrator’s password).
//
// The chip unlocks the disk only during early start-up: the initrd extends
// PCR 11 right after (zirah-pcr-close), so once Zirah runs the chip gives
// the key to nobody, this helper included. So the first start also gives the
// disk a management key (a random key in a key slot of its own, kept inside
// the encrypted partition at /var/lib/zirah/disk/management.key, root only):
// that's how everything here gets in, after the administrator's password, and
// the PIN or password now isn't asked (it can't be checked: the chip doesn't
// answer). Whoever can read that file has the disk open already. Its key slot
// is marked with a token of Zirah's own ("zirah-management") so it never
// counts as a start-up password. A disk made before it existed is changed as
// it was: with the PIN or password now, or the recovery key.
//
//   zirah-disk-helper status              one line of JSON, also kept in /run/zirah/disk.json for
//                                          everyone to read (zirah-disk-status.service at start-up):
//       {"encrypted":true,"tpm":true,"chip":true,"hasPin":false,"hasPassword":false,"emptyKey":false,
//        "hasRecoveryKey":true,"chipFailed":false,"managed":true,"device":"/dev/nvme0n1p8"}
//       tpm: the computer has a security chip; chip: the disk's key is sealed to it; hasPin: the
//       chip asks for a PIN at start (Strict); hasPassword: a start-up password (no chip);
//       emptyKey: it still opens without one (a first start without a chip, before Welcome);
//       emptyKeyKnown: false when that couldn't be checked (too little free memory for the key
//       slots' check, three tries), so neither emptyKey nor hasPassword is known;
//       chipFailed: at this start the chip didn't unlock the disk (a chip that was reset or
//       replaced: someone typed the recovery key), so it wants setting up again (set-pin).
//       Wrong PINs and the chip's lockout aren't the chip failing. managed: the management
//       key gets in, so nothing below needs the PIN, the password or the recovery key typed.
//   zirah-disk-helper set-pin             standard input: the new PIN (6 to 32 digits; an empty line
//                                          takes the PIN away: the chip alone), then the PIN now, if
//                                          there is one, or the recovery key. The chip's key is sealed
//                                          again, with the same signed policy (so this also sets up a
//                                          chip that was reset or replaced, with the recovery key)
//   zirah-disk-helper set-password        standard input: the new start-up password (8 or more
//                                          characters), then the one now (none while the empty key is
//                                          there, which it replaces). Only on a disk without the chip.
//                                          Never in key slot 0 (the empty key's: see setPassword)
//   zirah-disk-helper make-recovery-key   prints a new recovery key once, in systemd's format (8
//                                          groups of 8 letters from c b d e f g h i j k l n r t u v,
//                                          joined by "-"), replacing any earlier one. Standard input:
//                                          what unlocks the disk when the chip can't alone (the PIN,
//                                          the start-up password or the recovery key)
//   zirah-disk-helper set-level standard|strict
//                                          Security Center's level: on a disk the chip unlocks, Strict
//                                          adds the PIN (standard input: the new PIN, then the recovery
//                                          key if the chip can't unlock now) and Standard takes it away
//                                          (standard input: an empty line, then the PIN now or the
//                                          recovery key); then the security service's level (root
//                                          may set it). One administrator's password for both.
//   zirah-disk-helper tidy-start          at start-up (zirah-disk-status.service): the start-up
//                                          partition's credentials that would change PCR 12, which the
//                                          chip slot binds, go: an older Zirah's install mark and
//                                          keyboard (moved to /loader/zirah/ first) and systemd-pcrlock's
//   zirah-disk-helper auto-reseal         at start-up: the chip refused only because Secure Boot's
//                                          settings changed (PCR 7), Secure Boot is on and Zirah's
//                                          key trusted, the chip alone (Standard): sealed again by
//                                          itself with the management key. Or this start came through
//                                          a firmware pass (the initrd found one and the chip, not the
//                                          recovery key, opened the disk while PCR 7 isn't what the main
//                                          slot was sealed under): sealed again under the new PCR 7, at
//                                          Strict with the PIN typed on the restart sheet. That PIN is
//                                          wiped here either way, used or not
//   zirah-disk-helper firmware-pass       before a restart for a firmware update or a new Secure Boot
//                                          block list (zirah-firmware-helper restart-update only: the
//                                          polkit rule refuses it through pkexec). Standard input: the
//                                          start-up PIN at Strict, else an empty line. Such a restart
//                                          changes what Secure Boot measures (PCR 7), so the main chip
//                                          slot would refuse once. This makes the disk a one-restart
//                                          "firmware pass" (zirah-pass-tpm make, firmware-pass-tpm.c):
//                                          a key slot of its own whose key the chip keeps under the same
//                                          signed PCR 11 and PCR 12 with nothing added, without PCR 7,
//                                          plus Zirah's chip counter at its value now (and the PIN at
//                                          Strict), in a LUKS2 token of type "zirah-firmware-pass". At
//                                          Strict the PIN is kept for the one reseal after
//                                          (/var/lib/zirah/disk/pass-pin, root only, on the encrypted
//                                          disk). The initrd's zirah-pass-end ends the pass at the next
//                                          start, whatever opened the disk, before anything on the disk
//                                          runs: the counter moves on (so no copy of the header opens
//                                          anything again), the slot and token go; tidy-start sweeps
//                                          what's left.
//                                          Refused: a pass already there (never two), no management
//                                          key, a PIN that isn't 6 to 32 digits at Strict. Not made
//                                          ("not needed", exit 0): no chip slot, or Secure Boot off or
//                                          Zirah's key not trusted (the disk asks for the recovery key
//                                          once then, as it would without Zirah's help).
//   zirah-disk-helper firmware-pass-end   the pass goes now, and its PIN (the restart didn't happen)
//   zirah-disk-helper reset               "Reset this computer" (standard input: the word "erase"):
//                                          the data partition (every account, file and setting) is
//                                          erased for good and made new at the next start, which is
//                                          a first start again (Welcome). Its LUKS header and key
//                                          slots are wiped (the data can't be decrypted any more) and
//                                          it leaves the partition table; the running system goes on
//                                          from memory until the restart this starts. Only on an
//                                          encrypted data partition (a disk Install Zirah set up)
//
// Nothing secret is ever an argument or in the environment: systemd-cryptenroll
// gets the PINs and passwords as credentials (cryptenroll.tpm2-pin, …) in a
// folder only root can read, removed when it's done.
//
// Exit codes: 0 fine, 2 wrong use, 3 refused (the reason is printed: the disk
// isn't encrypted, the PIN isn't 6 to 32 digits, that PIN or password isn't
// right), 4 a system tool failed (its last words are printed).
#include "helperutil.h"

#include <dirent.h>
#include <dlfcn.h>
#include <poll.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <map>
#include <regex>
#include <set>

using namespace helper;

namespace {

const char *kCryptenroll = "/usr/bin/systemd-cryptenroll";
// The public half of Zirah's initrd PCR key (scripts/build.sh), as the image ships it: it signs
// only PCR 11's value on entering the initrd, so a chip slot bound to it opens only there
const char *kPcrKey = "/usr/lib/systemd/tpm2-pcr-public-key.pem";
// And two more PCRs, as the initrd's zirah-data-partition binds them:
//   7, Secure Boot's state and keys, at its value when the key is sealed: with Secure Boot off
//     anyone could start a program of their own that extends PCR 11 as Zirah's start file would;
//     turning it off, or a change to its keys (a db/dbx update), makes the chip refuse until the
//     key is sealed again (auto-reseal, or "Set up the chip" in Security Center);
//   12 at its value when nothing was added at start (all zeros): systemd-stub measures there what
//     isn't part of the signed start file (a command line from the boot menu with Secure Boot
//     off, the SMBIOS extra command line, credentials and add-ons from the start-up partition).
const char *kPcrs = "--tpm2-pcrs=7+12:sha256=0000000000000000000000000000000000000000000000000000000000000000";
// What the key was sealed under, written with each seal (and by the initrd at the first start):
// "pcr7=<PCR 7 then>" and "srk=<sha256 of the chip's storage key>", so a start the chip refused
// can be told apart: Secure Boot's settings changed (PCR 7 differs, same chip) or another chip
const char *kChipState = "/var/lib/zirah/disk/chip-state";
const char *kStatusFile = "/run/zirah/disk.json";

// The management key (see above), and the type of the token that marks its key slot
const char *kManagementKey = "/var/lib/zirah/disk/management.key";
const char *kManagementToken = "zirah-management";

// Set once the chip's key was sealed again at this start, so a failure the
// journal still shows from the start itself isn't reported any more
const char *kChipRenewed = "/run/zirah/disk-chip-renewed";
// Set when auto-reseal sealed it again by itself at this start (Security Center says so)
const char *kResealed = "/run/zirah/disk-resealed";

// The firmware pass (see firmware-pass above): the token type marking its key slot, the PIN kept
// for the one reseal after it (Strict), what the initrd's zirah-pass-end found at this start,
// the initrd's mark that the pass opened the disk at this start (zirah-unlock), and the program
// that makes and ends passes (zirah-pass-tpm.c)
const char *kPassToken = "zirah-firmware-pass";
const char *kPassPin = "/var/lib/zirah/disk/pass-pin";
const char *kPassEnded = "/run/zirah-pass/ended";
const char *kPassUsed = "/run/zirah-pass/used";
const char *kPassTool = "/usr/libexec/zirah/zirah-pass-tpm";

struct Disk
{
    bool encrypted = false, tpm = false, chip = false, hasPin = false, hasPassword = false, emptyKey = false,
         hasRecoveryKey = false, chipFailed = false, managed = false, resealed = false;
    // The empty-key check could be made (false: libcryptsetup couldn't try a key slot, as when there
    // isn't memory enough for its key derivation; then neither "opens without a password" nor "a
    // password unlocks it" is known, and hasPassword stays false)
    bool emptyKeyKnown = true;
    // The chip refused at this start because Secure Boot's settings changed (PCR 7), and the key
    // wasn't sealed again by itself: "sb-off" (Secure Boot is off now, or Zirah's key isn't
    // trusted: sealing it then would be the weaker seal, so only "Set up anyway"), "pin" (Strict:
    // sealing again needs the PIN), "auto" (auto-reseal does it at this start), "extra"
    // (something was added to this start, PCR 12: rightly refused, nothing to set up), or ""
    std::string sealWait;
    std::string device;               // the LUKS partition under the mapping (/dev/nvme0n1p8)
    std::vector<int> passwordSlots;   // keyslots no token holds: start-up passwords (or the empty key)
    int managementSlot = -1;          // the management key's
    std::vector<int> passSlots;       // a firmware pass's (normally none; never more than one made)
    unsigned long long dataOffset = 0;   // where the encrypted data starts: the header and key slots are before it
};

std::string firstLine(const std::string &path) { return trim(readFile(path, 4096)); }

// ---- a small JSON reader, for the LUKS2 header -------------------------------------------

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
};

struct JsonReader
{
    const std::string &t;
    size_t i = 0;
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r')) ++i; }
    bool eat(char c) { ws(); if (i < t.size() && t[i] == c) { ++i; return true; } return false; }
    std::string string()
    {
        std::string out;
        if (!eat('"')) return out;
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c == '\\' && i < t.size()) {
                c = t[i++];
                if (c == 'u') { i += 4; c = '?'; }
                else if (c == 'n') c = '\n';
            }
            out += c;
        }
        ++i;
        return out;
    }
    J value(int depth = 0)
    {
        J v;
        ws();
        if (i >= t.size() || depth > 32) return v;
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
            i = end && end > t.c_str() + i ? size_t(end - t.c_str()) : i + 1;
        }
        return v;
    }
};

// The LUKS2 header's JSON area (the primary copy at the start of the partition):
// keyslots, and the tokens systemd-cryptenroll and systemd-repart leave there
std::string luks2Json(const std::string &device)
{
    const int fd = open(device.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    unsigned char bin[4096];
    std::string json;
    if (pread(fd, bin, sizeof bin, 0) == ssize_t(sizeof bin) && std::memcmp(bin, "LUKS\xba\xbe", 6) == 0 && bin[6] == 0 && bin[7] == 2) {
        unsigned long long size = 0;
        for (int i = 8; i < 16; ++i) size = (size << 8) | bin[i];
        if (size > 4096 && size <= (4u << 20)) {
            json.resize(size - 4096);
            if (pread(fd, json.data(), json.size(), 4096) != ssize_t(json.size())) json.clear();
            const size_t nul = json.find('\0');
            if (nul != std::string::npos) json.resize(nul);
        }
    }
    close(fd);
    return json;
}

// ---- running systemd-cryptenroll ---------------------------------------------------------

struct Run
{
    int status = -1;
    std::string out, err;
};

// A program (no shell), its standard output and error apart; the secrets it
// needs as credentials in a folder of their own ($CREDENTIALS_DIRECTORY)
Run runWithCredentials(const std::vector<std::string> &argv, const std::map<std::string, std::string> &credentials)
{
    Run r;
    std::string credDir;
    if (!credentials.empty()) {
        mkdir("/run/zirah", 0755);
        char tmpl[] = "/run/zirah/disk-helper.XXXXXX";
        if (!mkdtemp(tmpl)) { r.err = "No room for the PIN or password: " + std::string(std::strerror(errno)); return r; }
        credDir = tmpl;
        chmod(credDir.c_str(), 0700);
        for (const auto &[name, value] : credentials)
            if (!writeFile(credDir + "/" + name, value, 0400)) { r.err = "The PIN or password couldn't be passed on."; break; }
    }
    auto cleanUp = [&] {
        if (credDir.empty()) return;
        for (const auto &c : credentials) {
            const std::string f = credDir + "/" + c.first;
            // Overwrite before removing: tmpfs, but still
            if (const int fd = open(f.c_str(), O_WRONLY | O_CLOEXEC); fd >= 0) {
                const std::string zeros(c.second.size(), '\0');
                ssize_t w = write(fd, zeros.data(), zeros.size());
                (void)w;
                close(fd);
            }
            unlink(f.c_str());
        }
        rmdir(credDir.c_str());
    };
    if (!r.err.empty()) { cleanUp(); return r; }

    int out[2], err[2];
    if (pipe(out) != 0) { cleanUp(); return r; }
    if (pipe(err) != 0) { close(out[0]); close(out[1]); cleanUp(); return r; }
    const pid_t pid = fork();
    if (pid < 0) { cleanUp(); return r; }
    if (pid == 0) {
        const int null = open("/dev/null", O_RDONLY);
        dup2(null, STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(err[1], STDERR_FILENO);
        close(out[0]); close(out[1]); close(err[0]); close(err[1]);
        std::vector<char *> args;
        for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        std::vector<std::string> envs{"PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LC_ALL=C.UTF-8", "SYSTEMD_COLORS=0", "SYSTEMD_EMOJI=0"};
        if (!credDir.empty()) envs.push_back("CREDENTIALS_DIRECTORY=" + credDir);
        std::vector<char *> env;
        for (std::string &e : envs) env.push_back(e.data());
        env.push_back(nullptr);
        execve(args[0], args.data(), env.data());
        _exit(127);
    }
    close(out[1]);
    close(err[1]);
    pollfd fds[2] = {{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
    int open_ = 2;
    char buf[4096];
    while (open_ > 0) {
        if (poll(fds, 2, -1) < 0) { if (errno == EINTR) continue; break; }
        for (int k = 0; k < 2; ++k) {
            if (fds[k].fd < 0 || !(fds[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const ssize_t n = read(fds[k].fd, buf, sizeof buf);
            if (n > 0) (k == 0 ? r.out : r.err).append(buf, size_t(n));
            else { close(fds[k].fd); fds[k].fd = -1; --open_; }
        }
    }
    int status = 0;
    waitpid(pid, &status, 0);
    r.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    cleanUp();
    return r;
}

std::string lastWords(const Run &r)
{
    std::string s = trim(r.err.empty() ? r.out : r.err);
    const size_t nl = s.rfind('\n');
    return nl == std::string::npos ? s : s.substr(nl + 1);
}

// ---- what this computer has -------------------------------------------------------------

// The device numbers ("259:3") of what is mounted at `where`, from mountinfo
std::string mountedAt(const std::string &where)
{
    const std::string info = readFile("/proc/self/mountinfo", 1 << 20);
    std::string found;
    size_t pos = 0;
    while (pos < info.size()) {
        size_t nl = info.find('\n', pos);
        if (nl == std::string::npos) nl = info.size();
        const std::string line = info.substr(pos, nl - pos);
        pos = nl + 1;
        // id parent major:minor root mountpoint …
        std::vector<std::string> f;
        size_t s = 0;
        while (f.size() < 5 && s < line.size()) {
            size_t e = line.find(' ', s);
            if (e == std::string::npos) e = line.size();
            f.push_back(line.substr(s, e - s));
            s = e + 1;
        }
        if (f.size() == 5 && f[4] == where) found = f[2];   // the last mount there wins
    }
    return found;
}

// A dm-crypt LUKS mapping: its partition underneath, or ""
std::string luksUnder(const std::string &majMin)
{
    if (majMin.empty() || majMin.rfind("0:", 0) == 0) return {};
    const std::string sys = "/sys/dev/block/" + majMin;
    if (firstLine(sys + "/dm/uuid").rfind("CRYPT-LUKS", 0) != 0) return {};
    DIR *d = opendir((sys + "/slaves").c_str());
    if (!d) return {};
    std::string under;
    while (const dirent *e = readdir(d))
        if (e->d_name[0] != '.') { under = std::string("/dev/") + e->d_name; break; }
    closedir(d);
    return under;
}

// libcryptsetup's messages: with no callback of its own it prints its warnings on standard
// output, in front of `status`'s JSON (Welcome then read "Disk not checked": on a computer with
// little free memory it warns "keyslot operation could fail as it requires more than available
// memory"). They go to standard error (the journal), never into an answer.
void libMessage(int level, const char *msg, void *)
{
    if (msg && level != 4) std::fprintf(stderr, "libcryptsetup: %s%s", msg, std::strchr(msg, '\n') ? "" : "\n");   // 4: CRYPT_LOG_DEBUG
}

void quietLibrary(void *lib)
{
    using SetLog = void (*)(void *, void (*)(int, const char *, void *), void *);
    if (auto setLog = reinterpret_cast<SetLog>(dlsym(lib, "crypt_set_log_callback"))) setLog(nullptr, libMessage, nullptr);
}

// libcryptsetup (which systemd already brings), loaded only for a check: a
// keyslot's check takes a second or two (that's the point of it), so only a
// few are tried. The first of these keyslots that `key` opens (-1: none). No
// name: only a check, nothing is opened. With `token`: that LUKS2 token is
// added for the keyslot found (its JSON names the type and the keyslot).
//
// unsure (when given): set when a slot couldn't be tried at all (an answer other than "not this
// key"), so "-1" doesn't mean "none of them" then.
int keyslotOpenedBy(const std::string &device, const std::vector<int> &slots, const std::string &key,
                    const std::string &token = {}, bool *unsure = nullptr)
{
    if (unsure) *unsure = false;
    if (slots.empty()) return -1;
    void *lib = dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { if (unsure) *unsure = true; return -1; }
    quietLibrary(lib);
    using Init = int (*)(void **, const char *);
    using Load = int (*)(void *, const char *, void *);
    using Activate = int (*)(void *, const char *, int, const char *, size_t, uint32_t);
    using TokenSet = int (*)(void *, int, const char *);
    using Free = void (*)(void *);
    auto init = reinterpret_cast<Init>(dlsym(lib, "crypt_init"));
    auto load = reinterpret_cast<Load>(dlsym(lib, "crypt_load"));
    auto activate = reinterpret_cast<Activate>(dlsym(lib, "crypt_activate_by_passphrase"));
    auto tokenSet = reinterpret_cast<TokenSet>(dlsym(lib, "crypt_token_json_set"));
    auto release = reinterpret_cast<Free>(dlsym(lib, "crypt_free"));
    int found = -1;
    void *cd = nullptr;
    if (init && load && activate && tokenSet && release && init(&cd, device.c_str()) == 0) {
        if (load(cd, "LUKS2", nullptr) == 0) {
            for (int slot : slots) {
                const int r = activate(cd, nullptr, slot, key.data(), key.size(), 0);
                if (r >= 0) { found = slot; break; }
                // -EPERM: not this key; -ENOENT: an empty slot. Anything else (-ENOMEM…): not tried
                if (r != -EPERM && r != -ENOENT && unsure) *unsure = true;
            }
            if (found >= 0 && !token.empty()) {
                const std::string json = "{\"type\":\"" + token + "\",\"keyslots\":[\"" + std::to_string(found) + "\"]}";
                if (tokenSet(cd, -1, json.c_str()) < 0) found = -1;   // CRYPT_ANY_TOKEN: a new one
            }
        }
        release(cd);
    } else if (unsure) {
        *unsure = true;
    }
    dlclose(lib);
    if (found >= 0 && unsure) *unsure = false;
    return found;
}

// Does the empty key still open one of these keyslots? (Only the password
// slots are tried, and only on a disk without the chip.) known: false when a
// slot couldn't be tried, after two more tries a few seconds apart (another
// program may have had the memory a moment ago).
bool emptyKeyOpens(const std::string &device, const std::vector<int> &slots, bool &known)
{
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (attempt) sleep(3);
        bool unsure = false;
        if (keyslotOpenedBy(device, slots, "", {}, &unsure) >= 0) { known = true; return true; }
        if (!unsure) { known = true; return false; }
    }
    known = false;
    return false;
}

// Firmware-pass markers whose key slot is gone (libcryptsetup leaves a token with no slots when
// its slot is wiped some other way): removed, so the header stays tidy
void dropEmptyPassMarkers(const std::string &device)
{
    const std::string text = luks2Json(device);
    JsonReader r{text};
    const J h = r.value();
    std::vector<int> empty;
    for (const auto &[id, token] : h["tokens"].o)
        if (token["type"].s == kPassToken && token["keyslots"].a.empty()) empty.push_back(std::atoi(id.c_str()));
    if (empty.empty()) return;
    void *lib = dlopen("libcryptsetup.so.12", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return;
    quietLibrary(lib);
    using Init = int (*)(void **, const char *);
    using Load = int (*)(void *, const char *, void *);
    using TokenSet = int (*)(void *, int, const char *);
    using Free = void (*)(void *);
    auto init = reinterpret_cast<Init>(dlsym(lib, "crypt_init"));
    auto load = reinterpret_cast<Load>(dlsym(lib, "crypt_load"));
    auto tokenSet = reinterpret_cast<TokenSet>(dlsym(lib, "crypt_token_json_set"));
    auto release = reinterpret_cast<Free>(dlsym(lib, "crypt_free"));
    void *cd = nullptr;
    if (init && load && tokenSet && release && init(&cd, device.c_str()) == 0) {
        if (load(cd, "LUKS2", nullptr) == 0)
            for (int id : empty) tokenSet(cd, id, nullptr);
        release(cd);
    }
    dlclose(lib);
}

// The management key, as its file has it (empty: none, or not root's alone)
std::string managementKey()
{
    struct stat st{};
    if (lstat(kManagementKey, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0 || (st.st_mode & 077) != 0) return {};
    std::string key = readFile(kManagementKey, 4096);
    while (!key.empty() && (key.back() == '\n' || key.back() == '\r')) key.pop_back();
    if (key.size() >= 32) return key;
    std::fill(key.begin(), key.end(), '\0');
    return {};
}

// A PCR's SHA-256 value as the kernel shows it ("" if it can't)
std::string pcrValue(int n)
{
    return firstLine("/sys/class/tpm/tpm0/pcr-sha256/" + std::to_string(n));
}

// The chip's storage key (SRK, as systemd-tpm2-setup saved it at this start), hashed: another
// chip has another one
std::string srkHash()
{
    const Run r = runWithCredentials({"/usr/bin/sha256sum", "/run/systemd/tpm2-srk-public-key.pem"}, {});
    const std::string h = r.status == 0 ? r.out.substr(0, r.out.find(' ')) : std::string();
    return h.size() == 64 ? h : std::string();
}

// Secure Boot is on now (the firmware's SecureBoot variable: 4 bytes of attributes, then 1)
bool secureBootOn()
{
    const std::string v = readFile("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", 64);
    return v.size() >= 5 && v[4] == 1;
}

// Zirah's Secure Boot certificate is trusted: in the firmware's db or MokManager's list (as
// Security Center's tile and Install Zirah check)
bool zirahKeyTrusted()
{
    const std::string der = readFile("/usr/share/zirah/secureboot/zirah-mok.der", 1 << 16);
    if (der.size() < 64) return false;
    std::vector<std::string> lists{"/sys/firmware/efi/mok-variables/MokListRT",
                                   "/sys/firmware/efi/efivars/db-d719b2cb-3d3a-4596-a3bc-dad00e67656f"};
    for (const char *n : {"", "1", "2", "3"})
        lists.push_back(std::string("/sys/firmware/efi/efivars/MokListRT") + n + "-605dab50-e046-4300-abb6-3dd810dd8b23");
    for (const std::string &l : lists)
        if (readFile(l, 4 << 20).find(der) != std::string::npos) return true;
    return false;
}

// What the key was sealed under (kChipState), and writing it after a seal
std::map<std::string, std::string> chipState()
{
    std::map<std::string, std::string> m;
    const std::string text = readFile(kChipState, 4096);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(pos, nl - pos);
        if (const size_t eq = line.find('='); eq != std::string::npos) m[line.substr(0, eq)] = line.substr(eq + 1);
        pos = nl + 1;
    }
    return m;
}
void keepChipState()
{
    const std::string pcr7 = pcrValue(7), srk = srkHash();
    if (pcr7.empty()) return;
    mkdir("/var/lib/zirah/disk", 0700);
    writeFile(kChipState, "pcr7=" + pcr7 + "\nsrk=" + srk + "\n", 0600);
}

// Did the chip leave the disk to the recovery key (or a password) at this start, for whatever
// reason? systemd-cryptsetup's words in the initrd (the journal keeps them)
bool fellBackAtStart()
{
    const Run r = runWithCredentials({"/usr/bin/journalctl", "--boot=0", "--output=cat", "--no-pager", "--quiet",
                                      "_SYSTEMD_UNIT=systemd-cryptsetup@root.service"}, {});
    return r.status == 0 && r.out.find("falling back to traditional unlocking") != std::string::npos;
}

// Did the security chip fail to unlock the disk at this start? What
// systemd-cryptsetup said in the initrd (the journal keeps it): "…falling back
// to traditional unlocking" means the recovery key (or a password) was typed
// instead. Not when that came from wrong PINs ("TPM2 PIN unlock failed") or
// the chip's lockout after too many of them ("…: No locks available", or the
// initrd's zirah-unlock leaving a locked-out chip out): the chip itself is
// fine then. What's left is a chip that was reset or replaced, or one that can't
// read the disk's key any more: set it up again with the recovery key.
bool chipFailedAtStart()
{
    if (access(kChipRenewed, F_OK) == 0) return false;
    const Run r = runWithCredentials({"/usr/bin/journalctl", "--boot=0", "--output=cat", "--no-pager", "--quiet",
                                      "_SYSTEMD_UNIT=systemd-cryptsetup@root.service"}, {});
    if (r.status != 0) return false;
    auto said = [&r](const char *words) { return r.out.find(words) != std::string::npos; };
    if (!said("falling back to traditional unlocking")) return false;
    // (zirah-unlock leaves a locked-out chip out of the start and says so)
    return !said("TPM2 PIN unlock failed") && !said("No locks available") && !said("security chip is locked out");
}

// The initrd's zirah-pass-end found a firmware pass at this start (root only, in /run)
bool passAtStart()
{
    struct stat st{};
    if (lstat(kPassEnded, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0) return false;
    return readFile(kPassEnded, 1024).find("present=yes\n") != std::string::npos;
}

// The pass itself opened the disk at this start: the initrd's zirah-unlock marks it once
// systemd-cryptsetup opened the disk with the key the chip unsealed (root only, in /run)
bool passUsedAtStart()
{
    struct stat st{};
    if (lstat(kPassUsed, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0) return false;
    return readFile(kPassUsed, 64).find("used=yes\n") != std::string::npos;
}

// The PIN kept for the pass's one reseal: there, and root's alone
bool passPinKept()
{
    struct stat st{};
    return lstat(kPassPin, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0 && (st.st_mode & 077) == 0 && st.st_size > 0;
}

// Read it once and wipe it, whatever happens next
std::string takePassPin()
{
    std::string pin;
    if (passPinKept()) pin = trim(readFile(kPassPin, 128));
    struct stat st{};
    if (lstat(kPassPin, &st) == 0 && S_ISREG(st.st_mode)) {
        if (const int fd = open(kPassPin, O_WRONLY | O_CLOEXEC | O_NOFOLLOW); fd >= 0) {
            const std::string zeros(size_t(std::max<off_t>(st.st_size, 64)), '\0');
            ssize_t w = write(fd, zeros.data(), zeros.size());
            (void)w;
            fsync(fd);
            close(fd);
        }
        unlink(kPassPin);
    }
    if (!std::regex_match(pin, std::regex("^[0-9]{6,32}$"))) {
        std::fill(pin.begin(), pin.end(), '\0');
        pin.clear();
    }
    return pin;
}

Disk look(bool checkEmptyKey = true)
{
    Disk d;
    d.tpm = firstLine("/sys/class/tpm/tpm0/tpm_version_major") == "2";
    // The data partition is mounted at /; /home and /var could be their own
    for (const char *where : {"/", "/home", "/var"}) {
        d.device = luksUnder(mountedAt(where));
        if (!d.device.empty()) break;
    }
    d.encrypted = !d.device.empty();
    if (!d.encrypted) return d;
    const J h = [&] { const std::string text = luks2Json(d.device); JsonReader r{text}; return r.value(); }();
    std::set<std::string> held;
    for (const auto &[id, token] : h["tokens"].o) {
        const std::string type = token["type"].s;
        for (const J &k : token["keyslots"].a) held.insert(k.s);
        if (type == "systemd-tpm2") {
            d.chip = true;
            if (token["tpm2-pin"].kind == J::Bool && token["tpm2-pin"].b) d.hasPin = true;
        } else if (type == "systemd-recovery") {
            d.hasRecoveryKey = true;
        } else if (type == kManagementToken && token["keyslots"].a.size() == 1) {
            d.managementSlot = std::atoi(token["keyslots"].a[0].s.c_str());
        } else if (type == kPassToken) {
            for (const J &k : token["keyslots"].a) d.passSlots.push_back(std::atoi(k.s.c_str()));
        }
    }
    for (const auto &[id, slot] : h["keyslots"].o)
        if (!held.count(id)) d.passwordSlots.push_back(std::atoi(id.c_str()));
    // The management key: its key slot is marked the first time it's seen here
    // (the initrd that made it has no LUKS tools for that). A key that opens
    // nothing doesn't count.
    if (std::string key = managementKey(); !key.empty()) {
        if (d.managementSlot < 0) {
            d.managementSlot = keyslotOpenedBy(d.device, d.passwordSlots, key, kManagementToken);
            if (d.managementSlot >= 0) std::erase(d.passwordSlots, d.managementSlot);
        }
        d.managed = d.managementSlot >= 0;
        std::fill(key.begin(), key.end(), '\0');
    }
    // The data segment's offset (bytes, as a string in LUKS2's JSON)
    for (const auto &[id, segment] : h["segments"].o) {
        const unsigned long long off = std::strtoull(segment["offset"].s.c_str(), nullptr, 10);
        if (off > 0 && (d.dataOffset == 0 || off < d.dataOffset)) d.dataOffset = off;
    }
    if (!d.chip && checkEmptyKey) d.emptyKey = emptyKeyOpens(d.device, d.passwordSlots, d.emptyKeyKnown);
    d.hasPassword = !d.passwordSlots.empty() && !d.emptyKey && d.emptyKeyKnown;
    d.chipFailed = d.chip && d.tpm && chipFailedAtStart();
    d.resealed = access(kResealed, F_OK) == 0;
    // The chip refused because Secure Boot's settings changed: PCR 7 isn't what the key was sealed
    // under, on the same chip, and nothing was added at start (PCR 12 zero: else it was refused for
    // that, rightly). Not "reset or replaced" then, whatever the journal says.
    if (d.chip && d.tpm && access(kChipRenewed, F_OK) == 0) return d;
    // Something added to this start (a command line, SMBIOS, credentials, add-ons: PCR 12 isn't
    // zero): the chip rightly refused; the next normal start unlocks by itself
    if (d.chip && d.tpm) {
        const std::string now12 = pcrValue(12);
        if (!now12.empty() && now12.find_first_not_of('0') != std::string::npos && fellBackAtStart()) {
            d.chipFailed = false;
            d.sealWait = "extra";
            return d;
        }
    }
    // This start came through a firmware pass: the initrd found one (and ended it), the pass's key
    // opened the disk (no recovery key), on the same chip, with nothing added (PCR 12 zero), and
    // PCR 7 isn't what the main slot was sealed under, so the main slot couldn't have opened it
    if (d.chip && d.tpm && d.managed && passAtStart() && passUsedAtStart() && !fellBackAtStart()) {
        const auto st = chipState();
        const auto p7 = st.find("pcr7"), srk = st.find("srk");
        const std::string now7 = pcrValue(7), now12 = pcrValue(12);
        if (p7 != st.end() && !now7.empty() && p7->second != now7 && srk != st.end() && !srk->second.empty()
            && srk->second == srkHash() && !now12.empty() && now12.find_first_not_of('0') == std::string::npos) {
            d.sealWait = !secureBootOn() || !zirahKeyTrusted() ? "sb-off" : (d.hasPin && !passPinKept()) ? "pin" : "pass";
            return d;
        }
    }
    if (d.chip && d.tpm && d.managed) {
        const auto st = chipState();
        const auto p7 = st.find("pcr7"), srk = st.find("srk");
        const std::string now7 = pcrValue(7), now12 = pcrValue(12);
        if (p7 != st.end() && !now7.empty() && p7->second != now7 && srk != st.end() && !srk->second.empty()
            && srk->second == srkHash() && now12.find_first_not_of('0') == std::string::npos && fellBackAtStart()) {
            d.chipFailed = false;
            d.sealWait = !secureBootOn() || !zirahKeyTrusted() ? "sb-off" : d.hasPin ? "pin" : "auto";
        }
    }
    return d;
}

std::string json(const Disk &d)
{
    auto b = [](bool v) { return v ? "true" : "false"; };
    return std::string("{\"encrypted\":") + b(d.encrypted) + ",\"tpm\":" + b(d.tpm) + ",\"chip\":" + b(d.chip)
         + ",\"hasPin\":" + b(d.hasPin) + ",\"hasPassword\":" + b(d.hasPassword) + ",\"emptyKey\":" + b(d.emptyKey)
         + ",\"emptyKeyKnown\":" + b(d.emptyKeyKnown)
         + ",\"hasRecoveryKey\":" + b(d.hasRecoveryKey) + ",\"chipFailed\":" + b(d.chipFailed)
         + ",\"managed\":" + b(d.managed) + ",\"resealed\":" + b(d.resealed) + ",\"sealWait\":\"" + d.sealWait
         + "\",\"secureBoot\":" + b(secureBootOn()) + ",\"firmwarePass\":" + b(!d.passSlots.empty())
         + ",\"device\":\"" + d.device + "\"}";
}

// What Control Panel and the shell read without asking anyone (no secrets in it)
void keep(const Disk &d)
{
    mkdir("/run/zirah", 0755);
    writeFile(kStatusFile, json(d) + "\n", 0644);
}

// ---- the commands -------------------------------------------------------------------------

std::vector<std::string> inputLines(size_t limit)
{
    std::string in;
    char buf[1024];
    ssize_t n;
    while (in.size() < limit && (n = read(STDIN_FILENO, buf, sizeof buf)) > 0) in.append(buf, size_t(n));
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < in.size() && lines.size() < 4) {
        size_t nl = in.find('\n', pos);
        if (nl == std::string::npos) nl = in.size();
        std::string l = in.substr(pos, nl - pos);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        lines.push_back(l);
        pos = nl + 1;
    }
    std::fill(in.begin(), in.end(), '\0');
    return lines;
}

bool isRecoveryKey(const std::string &s)
{
    static const std::regex shape("^([cbdefghijklnrtuv]{8}-){7}[cbdefghijklnrtuv]{8}$");
    return std::regex_match(s, shape);
}

// How systemd-cryptenroll gets into the disk to change it: the management
// key; on a disk made before it, the chip (with its PIN), the empty key, or a
// password / the recovery key typed in
struct Unlock
{
    std::vector<std::string> args;
    std::map<std::string, std::string> credentials;
    std::string refusal;     // can't: why
};

Unlock unlockWith(const Disk &d, const std::string &secret)
{
    Unlock u;
    if (d.managed) {
        u.args = {std::string("--unlock-key-file=") + kManagementKey};
    } else if (isRecoveryKey(secret)) {
        // The recovery key opens the disk as a password does
        u.credentials["cryptenroll.passphrase"] = secret;
    } else if (d.chip && d.tpm) {
        u.args = {"--unlock-tpm2-device=auto"};
        if (d.hasPin) {
            if (secret.empty()) u.refusal = "Type your start-up PIN first.";
            u.credentials["cryptenroll.tpm2-pin"] = secret;
        }
    } else if (d.emptyKey) {
        u.args = {"--unlock-key-file=/dev/null"};
    } else if (!secret.empty()) {
        u.credentials["cryptenroll.passphrase"] = secret;
    } else {
        u.refusal = d.chip ? "The security chip isn’t there to unlock the disk: type your recovery key."
                           : "Type your start-up password first.";
    }
    return u;
}

// systemd-cryptenroll's words, for a person: was it the PIN or password?
int failed(const Run &r, const Unlock &u, const char *what)
{
    if (r.status == 127) return refuse("systemd-cryptenroll isn’t installed.", 4);
    const std::string all = r.err + r.out;
    const bool denied = all.find("Operation not permitted") != std::string::npos || all.find("Permission denied") != std::string::npos
                     || all.find("Bad PIN") != std::string::npos || all.find("Invalid PIN") != std::string::npos
                     || all.find("PIN unlock failed") != std::string::npos
                     || all.find("No such device or address") != std::string::npos;
    if (denied && !u.credentials.empty()) {
        const bool pin = u.credentials.count("cryptenroll.tpm2-pin");
        return refuse(pin ? "That PIN isn’t right." : "That password or recovery key isn’t right.", 3);
    }
    return refuse(std::string(what) + ": " + lastWords(r), 4);
}

// The chip's key sealed again, with the PIN or without (an empty one), so
// this also sets up a chip that was reset or replaced; current: the PIN now,
// or the recovery key, on a disk without the management key. Both are wiped
// here.
int changePin(std::string &pin, std::string &current)
{
    const bool withPin = !pin.empty();
    if (withPin && !std::regex_match(pin, std::regex("^[0-9]{6,32}$"))) return refuse("The PIN is 6 to 32 digits.", 3);
    const Disk d = look(false);
    if (!d.encrypted) return refuse("This disk isn’t encrypted, so there’s no PIN to set.", 3);
    if (!d.chip) return refuse("This disk isn’t locked to a security chip, so it takes a start-up password, not a PIN.", 3);
    if (!d.tpm) return refuse("The security chip isn’t there, so the PIN can’t be set now.", 3);
    if (access(kPcrKey, R_OK) != 0) return refuse("Zirah’s signing key for the security chip is missing from this system.", 4);
    const Unlock u = unlockWith(d, current);
    if (!u.refusal.empty()) return refuse(u.refusal, 3);
    // The chip's key sealed again, the same policy (Zirah's signed PCR 11, PCR 7
    // as it is now, PCR 12 with nothing added), with or without the PIN; then the old one goes. No
    // pcrlock policy either (systemd-cryptenroll would add the one
    // systemd-pcrlock keeps in /var/lib/systemd/pcrlock.json, which a
    // firmware update breaks): --tpm2-pcrlock= empty
    std::vector<std::string> args{kCryptenroll, "--tpm2-device=auto", kPcrs, "--tpm2-pcrlock=",
                                  std::string("--tpm2-public-key=") + kPcrKey,
                                  "--tpm2-public-key-pcrs=11", std::string("--tpm2-with-pin=") + (withPin ? "yes" : "no"),
                                  "--wipe-slot=tpm2"};
    // The chip set up again (reset or replaced) without a PIN: the policy is the
    // same as the old slot's, and systemd-cryptenroll then does nothing at all
    // ("This PCR set is already enrolled, executing no operation", seen in
    // QEMU). So the old chip's slot goes first, opened with the management key
    // (or the recovery key), which still opens the disk meanwhile; then the new
    // one is made.
    if (!withPin && !d.hasPin) {
        if (!d.managed && !isRecoveryKey(current)) return 0;   // the chip works: nothing to change
        std::vector<std::string> wipe{kCryptenroll, "--wipe-slot=tpm2"};
        wipe.insert(wipe.end(), u.args.begin(), u.args.end());
        wipe.push_back(d.device);
        const Run w = runWithCredentials(wipe, u.credentials);
        if (w.status != 0) return failed(w, u, "The old security chip’s key wasn’t removed");
        args.pop_back();   // nothing left to wipe after the new one
    }
    args.insert(args.end(), u.args.begin(), u.args.end());
    args.push_back(d.device);
    std::map<std::string, std::string> creds = u.credentials;
    if (withPin) creds["cryptenroll.new-tpm2-pin"] = pin;
    const Run r = runWithCredentials(args, creds);
    std::fill(pin.begin(), pin.end(), '\0');
    std::fill(current.begin(), current.end(), '\0');
    // Sealed by this chip now: whatever the journal says about this start, it unlocks again
    if (r.status == 0) {
        writeFile(kChipRenewed, "The security chip's key was sealed again at this start.\n", 0644);
        keepChipState();
    }
    const Disk after = look();
    keep(after);
    if (r.status != 0) return failed(r, u, "The PIN wasn’t set");
    if (!after.chip || after.hasPin != withPin) return refuse("The PIN wasn’t set: the disk doesn’t show it.", 4);
    return 0;
}

int setPin()
{
    const std::vector<std::string> in = inputLines(256);
    std::string pin = in.size() > 0 ? in[0] : "", current = in.size() > 1 ? in[1] : "";
    return changePin(pin, current);
}

// Security Center's level switch: Strict is the chip and a PIN, Standard the
// chip alone (docs/design.md, the Standard/Strict table), on a disk the chip
// unlocks; elsewhere only the security service's level changes. The disk
// first: if its PIN can't be changed, the level stays as it was.
int setLevel(const std::string &level)
{
    if (level != "standard" && level != "strict") return refuse("The level is standard or strict.", 2);
    const std::vector<std::string> in = inputLines(256);
    std::string pin = in.size() > 0 ? in[0] : "", current = in.size() > 1 ? in[1] : "";
    const Disk d = look(false);
    const bool strict = level == "strict";
    if (d.encrypted && d.chip && d.tpm && strict != d.hasPin) {
        if (strict && pin.empty()) return refuse("Strict needs a start-up PIN.", 3);
        if (!strict) {   // the chip alone: no new PIN, whatever came
            std::fill(pin.begin(), pin.end(), '\0');
            pin.clear();
        }
        const int rc = changePin(pin, current);
        if (rc != 0) return rc;
    }
    std::fill(pin.begin(), pin.end(), '\0');
    std::fill(current.begin(), current.end(), '\0');
    const Run r = runWithCredentials({"/usr/bin/busctl", "call", "--timeout=20", "org.zirah.Security", "/org/zirah/Security",
                                      "org.zirah.Security1", "SetLevel", "s", level}, {});
    if (r.status != 0)
        return refuse(d.encrypted && d.chip ? "The disk’s PIN is set, but the security level wasn’t changed: " + lastWords(r)
                                            : "The security level wasn’t changed: " + lastWords(r), 4);
    return 0;
}

// "Reset this computer": the data partition goes for good, and the next start
// is a first start (the initrd makes it new, encrypted and locked to this
// computer's chip again, as Install Zirah's mark asks; then Welcome). Its
// table entry goes first (sfdisk, without asking the kernel to re-read: the
// running system keeps its partition until the restart); if that fails,
// nothing has changed. Then the LUKS header, both copies, and every key slot
// are overwritten with zeros: without them the data can't be decrypted, by
// the chip, a PIN, a password or the recovery key. The encrypted data itself
// (after the header) is what the running system still uses, and is left to be
// overwritten. Then the computer restarts.
int reset()
{
    const std::vector<std::string> in = inputLines(64);
    if (in.empty() || in[0] != "erase") return refuse("Confirm by typing the word asked for.", 2);
    const Disk d = look(false);
    if (!d.encrypted) return refuse("Only Zirah installed on a disk can be reset this way: this disk isn’t encrypted.", 3);
    if (d.dataOffset < (1u << 20) || d.dataOffset > (256u << 20)) return refuse("The disk’s encryption header doesn’t look as expected, so nothing was changed.", 4);
    // The partition (vda5, nvme0n1p8), the disk it's on, and its number there
    const std::string name = d.device.substr(d.device.rfind('/') + 1);
    const std::string sys = "/sys/class/block/" + name;
    const std::string number = firstLine(sys + "/partition");
    char *real = realpath(sys.c_str(), nullptr);
    std::string disk;
    if (real) {
        std::string p = real;
        std::free(real);
        p = p.substr(0, p.rfind('/'));
        disk = p.substr(p.rfind('/') + 1);
    }
    const std::string uevent = readFile(sys + "/uevent", 8192);
    if (number.empty() || disk.empty() || !std::regex_match(number, std::regex("^[0-9]{1,3}$"))
        || access(("/sys/class/block/" + disk + "/" + name).c_str(), F_OK) != 0)
        return refuse("The data partition’s disk wasn’t found, so nothing was changed.", 4);
    if (uevent.find("\nPARTNAME=zirah-data\n") == std::string::npos)
        return refuse("The encrypted partition isn’t Zirah’s data partition, so nothing was changed.", 4);

    // 1. Out of the partition table (the next start makes it anew)
    const Run del = runWithCredentials({"/usr/sbin/sfdisk", "--no-reread", "--no-tell-kernel", "--delete", "/dev/" + disk, number}, {});
    if (del.status != 0) return refuse("The computer wasn’t reset: " + lastWords(del), 4);
    // 2. The header and key slots, gone
    bool wiped = false;
    if (const int fd = open(d.device.c_str(), O_WRONLY | O_CLOEXEC); fd >= 0) {
        const std::string zeros(1 << 20, '\0');
        unsigned long long done = 0;
        wiped = true;
        while (done < d.dataOffset && wiped) {
            const size_t n = size_t(std::min<unsigned long long>(zeros.size(), d.dataOffset - done));
            wiped = pwrite(fd, zeros.data(), n, off_t(done)) == ssize_t(n);
            done += n;
        }
        wiped = fsync(fd) == 0 && wiped;
        close(fd);
    }
    if (!wiped) std::fprintf(stderr, "The old encryption header couldn’t be overwritten now; the next start writes over it.\n");
    // The start-up screen's keyboard goes with the other settings (Welcome sets it again)
    const Run where = runWithCredentials({"/usr/bin/bootctl", "--print-boot-path"}, {});
    const std::string boot = trim(where.out);
    if (where.status == 0 && !boot.empty() && boot[0] == '/' && boot.find('\n') == std::string::npos)
        unlink((boot + "/loader/zirah/keyboard").c_str());
    unlink(kStatusFile);
    std::printf("reset\n");
    std::fflush(stdout);
    // 3. Start again
    runWithCredentials({"/usr/bin/systemctl", "reboot", "--no-wall", "--no-block"}, {});
    return 0;
}

// ---- the firmware pass -------------------------------------------------------------------

// The pass ends (zirah-pass-tpm end): Zirah's chip counter moves on and goes first, so no copy
// of the pass opens anything again, then its key slots and tokens (wiping a slot needs no key).
// Done whether or not the header still shows a pass: the counter may be there without one. Then
// the header is read again.
bool wipePass(const Disk &d)
{
    if (!d.encrypted) return true;
    const Run r = runWithCredentials({kPassTool, "end", d.device}, {});
    if (r.status != 0) std::fprintf(stderr, "The firmware pass wasn't removed: %s\n", lastWords(r).c_str());
    dropEmptyPassMarkers(d.device);
    return r.status == 0 && look(false).passSlots.empty();
}

// See the usage at the top. Refusals first, then the pass (zirah-pass-tpm make does it all or
// nothing: the counter, the sealed key, its slot and token), then the PIN; any failure takes
// everything back.
int firmwarePass()
{
    const std::vector<std::string> in = inputLines(256);
    std::string pin = in.size() > 0 ? in[0] : "";
    auto wipePin = [&pin] { std::fill(pin.begin(), pin.end(), '\0'); pin.clear(); };
    const Disk d = look(false);
    if (!d.encrypted || !d.chip || !d.tpm) {
        wipePin();
        std::printf("not needed: the disk isn't locked to a security chip\n");
        return 0;
    }
    if (!d.passSlots.empty()) {
        wipePin();
        return refuse("A firmware pass is there already; it goes at the next start. No second one is made.", 3);
    }
    if (!secureBootOn() || !zirahKeyTrusted()) {
        wipePin();
        std::printf("not needed: Secure Boot is off or doesn't trust Zirah's key, so the disk asks for its recovery key once\n");
        return 0;
    }
    if (!d.managed) {
        wipePin();
        return refuse("The disk has no management key (it was set up by an older Zirah), so it can't be readied: it will ask for its recovery key once.", 3);
    }
    if (d.hasPin && !std::regex_match(pin, std::regex("^[0-9]{6,32}$"))) {
        wipePin();
        return refuse("Type your start-up PIN: 6 to 32 digits.", 3);
    }
    if (!d.hasPin) wipePin();
    if (access(kPcrKey, R_OK) != 0) {
        wipePin();
        return refuse("Zirah’s signing key for the security chip is missing from this system.", 4);
    }

    // The pass: its own key slot, the key sealed by the chip under Zirah's signed PCR 11, PCR 12
    // with nothing added and Zirah's counter at its value now (and the PIN at Strict), without
    // PCR 7. The PIN goes as a credential (a file only root reads), never an argument.
    std::map<std::string, std::string> creds;
    if (d.hasPin) creds["pass-pin"] = pin;
    const Run r = runWithCredentials({kPassTool, "make", d.device, "--unlock-key-file", kManagementKey,
                                      "--pcr-key", kPcrKey},
                                     creds);
    if (r.status != 0) {
        wipePin();
        return refuse("The firmware pass wasn’t made: " + lastWords(r), r.status == 1 ? 3 : 4);
    }
    // Strict: the PIN for the one reseal after (on the encrypted disk, root only)
    if (d.hasPin) {
        mkdir("/var/lib/zirah/disk", 0700);
        if (!writeFile(kPassPin, pin + "\n", 0600)) {
            wipePin();
            wipePass(look(false));
            return refuse("The firmware pass wasn’t made: the PIN couldn’t be kept for the reseal after.", 4);
        }
    }
    wipePin();
    keep(look());
    std::printf("%s, for the next start only\n", trim(r.out).c_str());
    return 0;
}

// The restart didn't happen: the pass goes now, and its PIN
int firmwarePassEnd()
{
    std::string pin = takePassPin();
    std::fill(pin.begin(), pin.end(), '\0');
    const Disk d = look(false);
    if (!d.encrypted) return 0;
    if (!wipePass(d)) return refuse("The firmware pass couldn’t be removed now; it goes at the next start.", 4);
    keep(look());
    std::printf("removed\n");
    return 0;
}

// At start-up (zirah-disk-status.service): the chip refused only because Secure Boot's settings
// changed (a db/dbx update, Secure Boot turned on again after it was sealed with it off), the
// recovery key opened the disk, Secure Boot is on now and Zirah's key trusted: the key is sealed
// again under the new PCR 7, with the management key, without asking (the person typed the
// recovery key, and nothing weaker is sealed: Secure Boot is on). With Secure Boot off, or at
// Strict (the PIN is needed), nothing happens here: Security Center asks.
int autoReseal()
{
    const Disk d = look(false);
    // The PIN kept for a firmware pass's reseal: taken (and wiped) whatever happens below; used
    // only when this start provably came through the pass
    std::string passPin = takePassPin();
    if (d.sealWait == "pass" && d.managed) {
        std::string pin = d.hasPin ? passPin : std::string(), none;
        std::fill(passPin.begin(), passPin.end(), '\0');
        if (d.hasPin && pin.empty()) return 0;   // Security Center asks for the PIN
        const int rc = changePin(pin, none);
        if (rc == 0) {
            writeFile(kResealed, "The security chip's key was sealed again by itself after a firmware update (the firmware pass).\n", 0644);
            std::printf("sealed again under the new PCR 7 after the firmware pass%s\n", d.hasPin ? ", with the PIN" : "");
        }
        return rc;
    }
    std::fill(passPin.begin(), passPin.end(), '\0');
    if (d.sealWait != "auto" || d.hasPin || !d.managed) return 0;
    std::string none, current;
    const int rc = changePin(none, current);
    if (rc == 0) {
        writeFile(kResealed, "The security chip's key was sealed again by itself: Secure Boot's settings had changed.\n", 0644);
        std::printf("sealed again under the new PCR 7 (Secure Boot is on, Zirah's key trusted)\n");
    }
    return rc;
}

// The start-up partition(s) Zirah starts from, as bootctl finds them
std::vector<std::string> bootDirs()
{
    std::vector<std::string> dirs;
    for (const char *which : {"--print-esp-path", "--print-boot-path"}) {
        const Run r = runWithCredentials({"/usr/bin/bootctl", which}, {});
        const std::string d = trim(r.out);
        if (r.status == 0 && !d.empty() && d[0] == '/' && d.find('\n') == std::string::npos
            && std::find(dirs.begin(), dirs.end(), d) == dirs.end())
            dirs.push_back(d);
    }
    return dirs;
}

// Credentials on the start-up partition are measured into PCR 12 by
// systemd-stub, and the chip slot binds PCR 12 to "nothing added at start".
// So an older Zirah's two (the install mark and the keyboard) move to plain
// files in /loader/zirah/, which the initrd reads as data, and
// systemd-pcrlock's policy credentials go. Anything else there stays: it
// isn't Zirah's (and the chip then rightly asks for the recovery key).
int tidyStart()
{
    // A firmware pass the initrd couldn't end (or one from a start without Zirah's initrd): its
    // counter (which may be there without a token: zirah-pass-tpm end looks at the chip), slots
    // and tokens
    if (const Disk d = look(false); d.encrypted && (d.tpm || !d.passSlots.empty())) {
        const Run r = runWithCredentials({kPassTool, "end", d.device}, {});
        if (r.out.find("present=yes") != std::string::npos && r.status == 0)
            std::printf("ended a firmware pass left on the disk\n");
        else if (r.out.find("present=yes") != std::string::npos)
            std::printf("a firmware pass is left on the disk: it couldn't be ended (%s)\n", lastWords(r).c_str());
        dropEmptyPassMarkers(d.device);
    } else if (d.encrypted) {
        dropEmptyPassMarkers(d.device);
    }
    static const std::regex pcrlock("^pcrlock\\.[A-Za-z0-9_.-]+\\.cred$");
    for (const std::string &boot : bootDirs()) {
        const std::string creds = boot + "/loader/credentials", own = boot + "/loader/zirah";
        DIR *dir = opendir(creds.c_str());
        if (!dir) continue;
        std::vector<std::string> names;
        while (dirent *e = readdir(dir)) names.push_back(e->d_name);
        closedir(dir);
        for (const std::string &n : names) {
            const std::string path = creds + "/" + n;
            if (n == "zirah.installed.cred" || n == "zirah.keyboard.cred") {
                const std::string to = own + (n == "zirah.installed.cred" ? "/installed" : "/keyboard");
                mkdir(own.c_str(), 0755);
                if (access(to.c_str(), F_OK) != 0) {
                    const std::string text = readFile(path, 512);
                    const std::string tmp = to + ".new";
                    if (!writeFile(tmp, text, 0644) || rename(tmp.c_str(), to.c_str()) != 0) { unlink(tmp.c_str()); continue; }
                }
                unlink(path.c_str());
                std::printf("moved %s to %s\n", path.c_str(), to.c_str());
            } else if (std::regex_match(n, pcrlock)) {
                unlink(path.c_str());
                std::printf("removed %s\n", path.c_str());
            }
        }
    }
    sync();
    return 0;
}

int setPassword()
{
    const std::vector<std::string> in = inputLines(4096);
    std::string password = in.size() > 0 ? in[0] : "", current = in.size() > 1 ? in[1] : "";
    if (password.size() < 8) return refuse("The start-up password is 8 or more characters.", 3);
    const Disk d = look();
    if (!d.encrypted) return refuse("This disk isn’t encrypted, so there’s no start-up password to set.", 3);
    if (d.chip) return refuse("The security chip unlocks this disk; it takes a PIN, not a start-up password.", 3);
    const Unlock u = unlockWith(d, current);
    if (!u.refusal.empty()) return refuse(u.refusal, 3);
    // The new password, then every other password (the empty key too) goes;
    // the recovery key and the management key stay (the slots are named by
    // number: to systemd-cryptenroll the management key's is a password's too)
    std::vector<std::string> args{kCryptenroll, "--password"};
    std::string wipe;
    for (int slot : d.passwordSlots) wipe += (wipe.empty() ? "" : ",") + std::to_string(slot);
    if (!wipe.empty()) args.push_back("--wipe-slot=" + wipe);
    args.insert(args.end(), u.args.begin(), u.args.end());
    args.push_back(d.device);
    std::map<std::string, std::string> creds = u.credentials;
    creds["cryptenroll.new-passphrase"] = password;
    const Run r = runWithCredentials(args, creds);
    // Key slot 0 is the empty key's (systemd-repart puts it there at the first start), and the
    // initrd tries the empty key there while no token holds the slot (zirah-unlock): one slow key
    // check before the question (4.4 s in the arm64 test machine). systemd-cryptenroll puts a new
    // key in the lowest free slot, so once the first password has replaced the empty key, every
    // second change landed in slot 0 and brought that wait back. A password that lands there (only
    // when slot 0 was free before) is added once more, now in the lowest free slot above 0, and
    // slot 0 goes. If that fails, the password stays in slot 0: it works, only the start waits.
    if (r.status == 0 && std::find(d.passwordSlots.begin(), d.passwordSlots.end(), 0) == d.passwordSlots.end()) {
        const Disk landed = look(false);
        if (std::find(landed.passwordSlots.begin(), landed.passwordSlots.end(), 0) != landed.passwordSlots.end()) {
            // The management key (still there) or else the new password (the old ones are gone) opens it
            std::vector<std::string> again{kCryptenroll, "--password", "--wipe-slot=0"};
            std::map<std::string, std::string> againCreds{{"cryptenroll.new-passphrase", password}};
            if (d.managed) again.push_back(std::string("--unlock-key-file=") + kManagementKey);
            else againCreds["cryptenroll.passphrase"] = password;
            again.push_back(d.device);
            const Run m = runWithCredentials(again, againCreds);
            for (auto &[name, value] : againCreds) std::fill(value.begin(), value.end(), '\0');
            if (m.status != 0)
                std::fprintf(stderr, "The start-up password stays in key slot 0 (moving it: %s)\n", lastWords(m).c_str());
        }
    }
    for (auto &[name, value] : creds) std::fill(value.begin(), value.end(), '\0');
    std::fill(password.begin(), password.end(), '\0');
    std::fill(current.begin(), current.end(), '\0');
    const Disk after = look();
    keep(after);
    if (r.status != 0) return failed(r, u, "The start-up password wasn’t set");
    if (after.emptyKey) return refuse("The start-up password was added, but the disk still opens without it.", 4);
    return 0;
}

int makeRecoveryKey()
{
    const std::vector<std::string> in = inputLines(4096);
    std::string current = in.size() > 0 ? in[0] : "";
    const Disk d = look();
    if (!d.encrypted) return refuse("This disk isn’t encrypted, so there’s no recovery key to make.", 3);
    const Unlock u = unlockWith(d, current);
    std::fill(current.begin(), current.end(), '\0');
    if (!u.refusal.empty()) return refuse(u.refusal, 3);
    std::vector<std::string> args{kCryptenroll, "--recovery-key", "--wipe-slot=recovery"};
    args.insert(args.end(), u.args.begin(), u.args.end());
    args.push_back(d.device);
    const Run r = runWithCredentials(args, u.credentials);
    keep(look());
    if (r.status != 0) return failed(r, u, "The recovery key wasn’t made");
    // systemd-cryptenroll prints the key alone on standard output (its words around it go to standard error)
    static const std::regex key("[cbdefghijklnrtuv]{8}(-[cbdefghijklnrtuv]{8}){7}");
    std::smatch m;
    if (!std::regex_search(r.out, m, key)) return refuse("The recovery key was made, but it couldn’t be read back. Make another.", 4);
    std::printf("%s\n", m.str().c_str());
    return 0;
}
}   // namespace

int main(int argc, char **argv)
{
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (geteuid() != 0) return refuse("This helper runs only as root.", 2);
    umask(022);
    // One at a time: at the first start Welcome and zirah-disk-status.service both ask for the
    // status, and two empty-key checks at once each want the key derivation's memory (on a 4 GB
    // computer one of them may then not get it). Held until this process ends.
    mkdir("/run/zirah", 0755);
    if (const int lock = open("/run/zirah/disk-helper.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0600); lock >= 0)
        while (flock(lock, LOCK_EX) < 0 && errno == EINTR) {}
    if (a.size() == 1 && a[0] == "status") {
        const Disk d = look();
        keep(d);
        std::printf("%s\n", json(d).c_str());
        return 0;
    }
    if (a.size() == 1 && a[0] == "set-pin") return setPin();
    // The same work as set-pin, under its own polkit action (org.zirah.disk.chip),
    // so the password card says what's being done
    if (a.size() == 1 && a[0] == "set-up-chip") return setPin();
    if (a.size() == 1 && a[0] == "set-password") return setPassword();
    if (a.size() == 1 && a[0] == "make-recovery-key") return makeRecoveryKey();
    if (a.size() == 2 && a[0] == "set-level") return setLevel(a[1]);
    if (a.size() == 1 && a[0] == "reset") return reset();
    if (a.size() == 1 && a[0] == "tidy-start") return tidyStart();
    if (a.size() == 1 && a[0] == "auto-reseal") return autoReseal();
    if (a.size() == 1 && a[0] == "firmware-pass") return firmwarePass();
    if (a.size() == 1 && a[0] == "firmware-pass-end") return firmwarePassEnd();
    return refuse("usage: zirah-disk-helper status | set-pin | set-up-chip | set-password | make-recovery-key | set-level standard|strict | reset"
                  " | firmware-pass | firmware-pass-end", 2);
}
