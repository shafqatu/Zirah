// zirah-welcome-helper: what Welcome (src/welcome, the first start) needs
// root for. Run only through pkexec, only for the zirah-welcome user greetd
// runs Welcome as (polkit action org.zirah.welcome.setup, which nobody gets
// but that user, by the rule 50-zirah-welcome.rules), and only while nobody
// has an account here yet: once the first account exists (a user number from
// 1000 to 59999), it refuses everything.
//
//   zirah-welcome-helper disk-status          zirah-disk-helper status (one line of JSON)
//   zirah-welcome-helper set-pin              zirah-disk-helper set-pin (the PIN on standard input)
//   zirah-welcome-helper set-password         zirah-disk-helper set-password (the start-up password
//                                              on standard input: a disk without the security chip)
//   zirah-welcome-helper make-recovery-key    zirah-disk-helper make-recovery-key (prints the key)
//   zirah-welcome-helper finish               the choices on standard input, one "key=value" a line,
//                                              the password last:
//       user=alex                  the account name
//       fullname=Alex Lee
//       language=en_GB             the language apps speak
//       formats=en_GB              dates, numbers and money
//       keyboard=gb                an XKB layout, and its variant (may be empty)
//       variant=
//       timezone=Europe/London
//       level=standard             or strict
//       theme=Frosted              dark=yes|no, accent=#2563EB (or empty: the theme's own)
//       camera=on                  on|off (the system's camera switch); mic=on|off (the person's)
//       firmware=daily             daily|manual|never: whether Zirah looks for firmware updates
//                                  (fwupd's list from the LVFS; zirah-firmware-helper set-check)
//       updates=auto               auto|ask|manual: how Zirah's own updates come (zirah-updated's SetMode)
//       problems=ask               ask|itself|never: problem reports (Welcome's Privacy step; only
//                                  when reports are on in this Zirah), kept in ~/.config/zirah/problems.json
//                                  with the time of the yes and the words' version for "itself"
//       ai=off                     on|off: the AI assistant (Welcome's step 8), and aimodel=qwen3-8b,
//                                  the listed model to download after setup
//       picture=/run/user/…/zirah-welcome/picture.png   (a round PNG Welcome drew; may be empty)
//       browser=firefox            firefox|chrome|edge|brave|chromium (Welcome's "Your web browser"),
//       webapps=yes                and whether web apps open in it too
//       password=…                 everything after "=" up to the end of the line
//   zirah-welcome-helper guest                Try Zirah from the install stick: a guest account
//                                              (zirah-guest, no password, its home in memory) for
//                                              greetd to log in. Standard input: language=, formats=,
//                                              keyboard=, variant=, timezone= as for finish, and
//                                              check=1 to open Zirah Doctor's "Will Zirah work on
//                                              this computer?" at its sign-in
//   zirah-welcome-helper end-guest            the guest gone again: logged out, its home and
//                                              account removed (Welcome at its start, and the
//                                              stick's zirah-install-stick at every start)
//   (finish also opens the places Install Zirah's "Choose my own" made, now
//   that an account owns them: zirah-parts-helper open-places)
//   zirah-welcome-helper carried              root only, not through pkexec (zirah-carried.service,
//                                              before the login screen): what the install stick
//                                              carried to this computer (/run/zirah-start/carry,
//                                              from the start-up partition's /loader/zirah/carry)
//                                              checked and applied: the Wi-Fi as iwd's network
//                                              file, the keyboard, language and time zone; what
//                                              Welcome should know in /run/zirah/carried (no
//                                              password); then the file wiped (zeros) and removed
//   zirah-welcome-helper carried-check        root only (zirah-check-carried.service, before the
//                                              add-ons are linked): the check of this computer the
//                                              stick carried (Zirah Doctor's report, and an add-on
//                                              tried with it: /run/zirah-start/check.json and
//                                              addons, from /loader/zirah) moved into /var/lib/zirah
//
// "finish" makes the account (zirah-users-helper add NAME FULLNAME admin:
// the first account is an administrator), lets it read the whole system log
// (systemd-journal, as Console expects of the first person), gives it the
// picture, and writes the person's own settings as them, in a new home only
// (look, languages, formats and privacy in ~/.config/zirah/shell.json, the
// keyboard in session.json, the web browser in browser.conf). Then the computer's side: the language made and
// set (zirah-settings-helper locale and system-locale), the keyboard for
// the login screen and the start-up screen (zirah-settings-helper keyboard:
// /etc/default/keyboard, and the credential on the start-up partition
// that tells the initrd), the time zone (timedatectl)
// and the security level (the security service), then the AI assistant
// turned on and its model's download started (the AI service, which root
// may ask without a password, at Strict too). What doesn't take there is
// printed as "note: …" lines and doesn't stop the person from starting.
//
// Exit codes: 0 fine, 2 wrong use, 3 refused (the reason is printed),
// 4 a system tool failed.
#include "helperutil.h"
#include "../common/checkid.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <map>
#include <regex>
#include <set>

using namespace helper;

namespace {
const char *kWelcomeUser = "zirah-welcome";
const char *kDiskHelper = "/usr/libexec/zirah/zirah-disk-helper";
const char *kUsersHelper = "/usr/libexec/zirah/zirah-users-helper";
const char *kSettingsHelper = "/usr/libexec/zirah/zirah-settings-helper";
const char *kPartsHelper = "/usr/libexec/zirah/zirah-parts-helper";
const char *kPictures = "/var/lib/zirah/users";
// Try Zirah (install stick only): the guest, its home a tmpfs that goes with
// it, and the marks Welcome, the shell and Install Zirah read
const char *kGuest = "zirah-guest";
const char *kGuestHome = "/home/zirah-guest";
const char *kGuestMark = "/run/zirah/guest";
const char *kStickChoices = "/run/zirah/stick-choices";
const char *kStickMark = "/run/zirah/install-stick";
// Zirah Doctor's "Will Zirah work on this computer?" asked the stick to start
// again (an add-on tried from the stick, board PcCheck step 5): the next guest
// opens the check where it was (zirah-doctor-helper check-restart writes it)
const char *kCheckResume = "/var/lib/zirah/checks/resume";
// …and the language, keyboard and time zone this Try was in, so Welcome can
// open the next one by itself in the same (nothing secret: no Wi-Fi)
const char *kCheckTry = "/var/lib/zirah/checks/try";

// Anyone with an account here: a user number from 1000 to 59999 (the same
// test zirah-greetd-start makes before it runs Welcome). The guest of Try
// Zirah doesn't count: it has no password and goes at the next start.
bool anyPerson()
{
    bool found = false;
    setpwent();
    while (const passwd *pw = getpwent())
        if (pw->pw_uid >= 1000 && pw->pw_uid < 60000 && std::string(pw->pw_name) != kGuest) { found = true; break; }
    endpwent();
    return found;
}

bool callerAllowed()
{
    const uid_t uid = caller();
    if (uid == 0) return true;   // root can do all of this anyway
    const passwd *pw = getpwuid(uid);
    return pw && std::string(pw->pw_name) == kWelcomeUser;
}

std::string lastWords(const std::string &out)
{
    std::string s = trim(out);
    const size_t nl = s.rfind('\n');
    return nl == std::string::npos ? s : s.substr(nl + 1);
}

std::string readInput(size_t limit)
{
    std::string in;
    char buf[4096];
    ssize_t n;
    while ((n = read(STDIN_FILENO, buf, sizeof buf)) > 0 && in.size() < limit) in.append(buf, size_t(n));
    return in;
}

// zirah-disk-helper's answer, passed on as it is; for `status` only its line
// of JSON (the last line that is one), whatever else came before it
int disk(const std::string &command, const std::string &input = {})
{
    const Result r = run({kDiskHelper, command}, input);
    if (r.status == 127) return refuse("The disk helper isn’t installed.", 4);
    if (r.status == 0 && command == "status") {
        std::string line, json;
        for (size_t at = 0; at <= r.out.size();) {
            const size_t end = std::min(r.out.find('\n', at), r.out.size());
            line = r.out.substr(at, end - at);
            if (!line.empty() && line.front() == '{' && line.back() == '}') json = line;
            at = end + 1;
        }
        if (json.empty()) return refuse("The disk helper's answer couldn't be read.", 4);
        std::printf("%s\n", json.c_str());
        return 0;
    }
    if (r.status == 0) std::fputs(r.out.c_str(), stdout);
    else std::fprintf(stderr, "%s\n", lastWords(r.out).c_str());
    return r.status;
}

bool match(const std::string &v, const char *re) { return std::regex_match(v, std::regex(re)); }

// A zone tzdata knows: a file in /usr/share/zoneinfo, or a link to one there
// (UTC is a link to Etc/UTC)
bool zoneKnown(const std::string &z)
{
    if (!match(z, "^[A-Za-z0-9_+-]+(/[A-Za-z0-9_+-]+){0,2}$")) return false;
    char *real = realpath(("/usr/share/zoneinfo/" + z).c_str(), nullptr);
    if (!real) return false;
    const std::string r = real;
    std::free(real);
    struct stat zs{};
    return r.rfind("/usr/share/zoneinfo/", 0) == 0 && stat(r.c_str(), &zs) == 0 && S_ISREG(zs.st_mode);
}

// "key=value" lines, at most LIMIT bytes of them
std::map<std::string, std::string> readChoices(size_t limit)
{
    const std::string in = readInput(limit);
    std::map<std::string, std::string> v;
    size_t pos = 0;
    while (pos < in.size()) {
        size_t nl = in.find('\n', pos);
        if (nl == std::string::npos) nl = in.size();
        const std::string line = in.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t eq = line.find('=');
        if (eq != std::string::npos) v[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return v;
}

// Writes FILE (under the person's home) as that person, so a link in their
// home can't make root write somewhere else; only when it isn't there yet
bool writeAsPerson(uid_t uid, gid_t gid, const std::string &name, const std::string &dir, const std::string &file,
                   const std::string &data)
{
    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        if (initgroups(name.c_str(), gid) != 0 || setgid(gid) != 0 || setuid(uid) != 0) _exit(1);
        // mkdir -p, one folder at a time
        for (size_t p = dir.find('/', 1); ; p = dir.find('/', p + 1)) {
            const std::string part = p == std::string::npos ? dir : dir.substr(0, p);
            if (mkdir(part.c_str(), 0700) != 0 && errno != EEXIST) _exit(1);
            if (p == std::string::npos) break;
        }
        const std::string path = dir + "/" + file;
        struct stat st{};
        if (lstat(path.c_str(), &st) == 0) _exit(0);   // theirs from before (a kept home): left as it is
        _exit(writeFile(path, data, 0600) ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int finish()
{
    // ---- what was chosen ----
    const std::string in = readInput(64 * 1024);
    std::map<std::string, std::string> v;
    std::string password;
    size_t pos = 0;
    while (pos < in.size()) {
        size_t nl = in.find('\n', pos);
        if (nl == std::string::npos) nl = in.size();
        const std::string line = in.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        if (key == "password") { password = line.substr(eq + 1); break; }
        v[key] = line.substr(eq + 1);
    }
    const std::string user = v["user"], fullName = v["fullname"];
    const std::string language = v["language"], formats = v["formats"];
    const std::string keyboard = v["keyboard"], variant = v["variant"], zone = v["timezone"];
    const std::string level = v["level"], theme = v["theme"], accent = v["accent"];
    const bool dark = v["dark"] == "yes", camera = v["camera"] != "off", mic = v["mic"] != "off";
    const bool ai = v["ai"] == "on";
    const std::string firmware = v["firmware"].empty() ? "daily" : v["firmware"];
    if (firmware != "daily" && firmware != "manual" && firmware != "never") return refuse("That firmware choice isn’t known.", 2);
    const std::string updates = v["updates"].empty() ? "auto" : v["updates"];
    if (updates != "auto" && updates != "ask" && updates != "manual") return refuse("That update choice isn’t known.", 2);
    // Problem reports (src/problems/CONTRACT.md): "itself" needs the date of the yes and the words' version
    const std::string problems = v["problems"].empty() ? "ask" : v["problems"];
    if (problems != "ask" && problems != "itself" && problems != "never") return refuse("That problem reports choice isn’t known.", 2);
    const std::string aiModel = v["aimodel"];
    // The web browser (Welcome's "Your web browser"): Firefox is built in; the
    // others come from Flathub after setup (Pending), which another part of
    // Zirah reads from browser.conf. Edge isn't made for ARM computers.
    const std::string browser = v["browser"].empty() ? "firefox" : v["browser"];
    static const std::set<std::string> browsers{"firefox", "chrome", "edge", "brave", "chromium"};
    if (!browsers.count(browser)) return refuse("That browser isn’t known.", 2);
#if defined(__aarch64__)
    if (browser == "edge") return refuse("Edge isn’t made for ARM computers.", 2);
#endif
    const bool webApps = v["webapps"] != "no";
    static const std::set<std::string> themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    if (!match(user, "^[a-z][a-z0-9_-]{0,30}$")) return refuse("That account name can’t be used.", 2);
    // Zirah's own names (the guest of Try Zirah, the first start's user)
    if (user.rfind("zirah-", 0) == 0) return refuse("That account name is Zirah’s own; choose another.", 2);
    if (password.empty()) return refuse("A password is needed.", 2);
    if (!language.empty() && !match(language, "^[a-z]{2,3}_[A-Z]{2}$")) return refuse("That language isn’t known.", 2);
    if (!formats.empty() && !match(formats, "^[a-z]{2,3}_[A-Z]{2}$")) return refuse("Those formats aren’t known.", 2);
    if (!keyboard.empty() && !match(keyboard, "^[a-z]{2,8}$")) return refuse("That keyboard isn’t known.", 2);
    if (!variant.empty() && !match(variant, "^[A-Za-z0-9_-]{1,32}$")) return refuse("That keyboard isn’t known.", 2);
    if (!zone.empty() && !zoneKnown(zone))
        return refuse("That time zone isn’t known.", 2);
    if (level != "standard" && level != "strict") return refuse("The level is standard or strict.", 2);
    if (!themes.count(theme)) return refuse("That look isn’t known.", 2);
    if (!accent.empty() && !match(accent, "^#[0-9A-Fa-f]{6}$")) return refuse("That accent isn’t a colour.", 2);
    // A model's id from Zirah's list (the AI service checks it's listed)
    if (ai && !aiModel.empty() && !match(aiModel, "^[a-z0-9][a-z0-9.-]{0,63}$")) return refuse("That model isn’t known.", 2);

    std::vector<std::string> notes;
    auto note = [&notes](const std::string &what, const Result &r) {
        notes.push_back(what + (r.out.empty() ? std::string() : ": " + lastWords(r.out)));
    };

    // ---- the account: an administrator, as the first one always is ----
    Result r = run({kUsersHelper, "add", user, fullName, "admin"}, password + "\n");
    std::fill(password.begin(), password.end(), '\0');
    if (r.status == 127) return refuse("The accounts helper isn’t installed.", 4);
    if (r.status != 0) return refuse(lastWords(r.out), r.status == 3 || r.status == 2 ? 3 : 4);
    const passwd *pw = getpwnam(user.c_str());
    if (!pw) return refuse("The account wasn’t made.", 4);
    // Copied at once: later getpw*/getgr* calls reuse the same buffer
    const uid_t uid = pw->pw_uid;
    const gid_t gid = pw->pw_gid;
    const std::string home = pw->pw_dir;
    if (getgrnam("systemd-journal")) {
        r = run({"/usr/bin/gpasswd", "--add", user, "systemd-journal"});
        if (r.status != 0) note("The system log stays closed to " + user, r);
    }

    // ---- the picture Welcome drew (read with the rights of whoever asked) ----
    if (const std::string pic = v["picture"]; !pic.empty()) {
        const int fd = openAsCaller(pic);
        std::string data;
        if (fd >= 0) {
            char buf[65536];
            ssize_t n;
            while ((n = read(fd, buf, sizeof buf)) > 0 && data.size() <= (2u << 20)) data.append(buf, size_t(n));
            close(fd);
        }
        static const std::string png("\x89PNG\r\n\x1a\n", 8);
        mkdir("/var/lib/zirah", 0755);
        mkdir(kPictures, 0755);
        if (data.size() > (2u << 20) || data.compare(0, 8, png) != 0
            || !writeFile(std::string(kPictures) + "/" + user + ".png", data, 0644))
            notes.push_back("The picture wasn’t kept");
    }

    // ---- the person's own settings, written as them ----
    const std::string config = home + "/.config/zirah";
    std::string prefs;
    if (!language.empty()) prefs += "\"region.languages\": \"" + language + "\", ";
    if (!formats.empty()) prefs += "\"region.formats\": \"" + formats + ".UTF-8\", ";
    // A person who is new here: the professor offers his tour once (src/shell/GuideHost.qml);
    // the shell offers it only where no settings exist yet, and these are written first
    prefs += "\"tour\": \"offer\", ";
    prefs += std::string("\"privacy.mic\": ") + (mic ? "true" : "false");
    // The camera is one switch for everyone (Control Panel › Privacy uses the same helper)
    if (!camera && helper::run({kSettingsHelper, "camera", "off"}).status != 0) notes.push_back("The camera wasn’t turned off; turn it off in Control Panel › Privacy");
    // Firmware updates: one setting for the computer (Control Panel › Updates & Recovery changes it)
    if (access("/usr/libexec/zirah/zirah-firmware-helper", X_OK) == 0
        && helper::run({"/usr/libexec/zirah/zirah-firmware-helper", "set-check", firmware}).status != 0)
        notes.push_back("Firmware updates weren’t set; choose in Control Panel › Updates & Recovery");
    // Zirah's own updates (only a sealed Zirah has the update service; "auto" is its default)
    if (updates != "auto" && access("/usr/lib/sysupdate.d", F_OK) == 0
        && helper::run({"/usr/bin/busctl", "--timeout=30", "call", "org.zirah.Updates", "/org/zirah/Updates", "org.zirah.Updates1", "SetMode", "s", updates}).status != 0)
        notes.push_back("How updates come wasn’t set; choose in Control Panel › Updates & Recovery");
    const std::string shell = "{\n    \"theme\": \"" + theme + "\",\n    \"dark\": " + (dark ? "true" : "false") + ",\n"
                            + (accent.empty() ? std::string() : "    \"accent\": \"" + accent + "\",\n")
                            + "    \"prefs\": { " + prefs + " }\n}\n";
    if (!writeAsPerson(uid, gid, user, config, "shell.json", shell)) notes.push_back("Your look wasn’t saved; choose it again in Control Panel");
    if (!keyboard.empty() && (keyboard != "us" || !variant.empty())) {
        std::string opts = "\"input/xkb_layout\": \"" + keyboard + "\"";
        if (!variant.empty()) opts += ", \"input/xkb_variant\": \"" + variant + "\"";
        if (!writeAsPerson(uid, gid, user, config, "session.json", "{\n    \"options\": { " + opts + " }\n}\n"))
            notes.push_back("Your keyboard wasn’t saved; choose it again in Control Panel");
    }
    // Problem reports: how they go (src/problems/core/store.cpp reads it). Only a
    // choice other than the plain "ask" is written; the words' version is 1, as
    // Welcome shows it (problems::kWords).
    if (problems != "ask") {
        std::string json = "{\n    \"mode\": \"" + problems + "\"";
        if (problems == "itself") {
            char when[32] = {};
            const time_t now = time(nullptr);
            struct tm utc{};
            if (gmtime_r(&now, &utc)) strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%SZ", &utc);
            json += ",\n    \"since\": \"" + std::string(when) + "\",\n    \"words\": 1";
        }
        json += "\n}\n";
        if (!writeAsPerson(uid, gid, user, config, "problems.json", json))
            notes.push_back("Your problem reports choice wasn’t saved; choose it in Control Panel › Privacy");
    }
    // The web browser, as QSettings reads it (Pending: one to download after setup)
    {
        std::string conf = "[Browser]\nChoice=" + browser + "\nWebApps=" + (webApps ? "true" : "false") + "\n";
        if (browser != "firefox") conf += "Pending=true\n";
        if (!writeAsPerson(uid, gid, user, config, "browser.conf", conf))
            notes.push_back("Your browser choice wasn’t saved; choose it in Control Panel");
    }

    // ---- the computer: language, keyboard at the login screen, time zone ----
    std::vector<std::string> made;
    for (const std::string &code : {language, formats}) {
        if (code.empty() || std::find(made.begin(), made.end(), code) != made.end()) continue;
        r = run({kSettingsHelper, "locale", code + ".UTF-8"});
        if (r.status == 0) made.push_back(code);
        else note("The formats " + code + " weren’t made", r);
    }
    // (Not through localectl: Debian's systemd lets nobody, not even root,
    // change the language or keyboard through localed)
    if (!language.empty() && std::find(made.begin(), made.end(), language) != made.end()) {
        const bool formatsMade = !formats.empty() && std::find(made.begin(), made.end(), formats) != made.end();
        r = formatsMade ? run({kSettingsHelper, "system-locale", language, formats}) : run({kSettingsHelper, "system-locale", language});
        if (r.status != 0) note("The computer’s language wasn’t set", r);
    }
    // The login screen's keyboard, and the start-up screen's (unlocking the
    // disk: its PIN or start-up password is typed there before Zirah starts)
    if (!keyboard.empty()) {
        r = variant.empty() ? run({kSettingsHelper, "keyboard", keyboard}) : run({kSettingsHelper, "keyboard", keyboard, variant});
        if (r.status != 0) note("The keyboard at start-up and on the login screen wasn’t set", r);
    }
    if (!zone.empty()) {
        r = run({"/usr/bin/timedatectl", "set-timezone", zone});
        if (r.status != 0) note("The time zone wasn’t set", r);
    }

    // ---- the security level (root may set it without asking) ----
    r = run({"/usr/bin/busctl", "call", "--timeout=20", "org.zirah.Security", "/org/zirah/Security", "org.zirah.Security1",
             "SetLevel", "s", level});
    if (r.status != 0) note("The security level stays Standard for now", r);

    // ---- the AI assistant: on, and its model's download started (it waits
    // for a network that isn't metered, and goes on after a restart) ----
    if (ai) {
        r = run({"/usr/bin/busctl", "call", "--timeout=20", "org.zirah.AI", "/org/zirah/AI", "org.zirah.AI1", "SetOn", "b", "true"});
        if (r.status != 0) note("The AI assistant stays off for now; turn it on in Control Panel › Professor", r);
        else if (!aiModel.empty()) {
            r = run({"/usr/bin/busctl", "call", "--timeout=20", "org.zirah.AI", "/org/zirah/AI", "org.zirah.AI1", "Download", "s", aiModel});
            if (r.status != 0) note("The AI model didn’t start downloading; choose it in Control Panel › Professor", r);
        }
    }

    // ---- the places Install Zirah's "Choose my own" made: now there's an
    // account to own them, made, written down and opened (zirah-parts-helper
    // open-places, which zirah-places.service also runs at each start) ----
    if (access("/run/zirah-start/installed", R_OK) == 0) {
        r = run({kPartsHelper, "open-places"});
        if (r.status != 0) note("The places made while installing open at the next start", r);
    }

    for (const std::string &n : notes) std::printf("note: %s\n", n.c_str());
    return 0;
}

// ---- what the install stick carried ----------------------------------------------------------

bool isHex(const std::string &s, size_t minBytes, size_t maxBytes)
{
    return s.size() % 2 == 0 && s.size() >= 2 * minBytes && s.size() <= 2 * maxBytes
        && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::string fromHex(const std::string &h)
{
    std::string out;
    for (size_t i = 0; i + 1 < h.size(); i += 2) out += char(std::stoi(h.substr(i, 2), nullptr, 16));
    return out;
}

std::string hexOf(const std::string &s)
{
    static const char *d = "0123456789abcdef";
    std::string out;
    for (unsigned char c : s) { out += d[c >> 4]; out += d[c & 15]; }
    return out;
}

// The file written over with zeros, to the disk, then removed
void wipe(const std::string &path)
{
    const int fd = open(path.c_str(), O_WRONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0) {
        struct stat st{};
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= 65536) {
            const std::string zeros(size_t(st.st_size), '\0');
            ssize_t w = write(fd, zeros.data(), zeros.size());
            (void)w;
            fsync(fd);
        }
        close(fd);
    }
    unlink(path.c_str());
    const std::string dir = path.substr(0, path.rfind('/'));
    const int d = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d >= 0) { fsync(d); close(d); }
}

// zirah-carried.service: the stick's choices, checked as strictly as the
// install helper checked them before writing (nothing signs the file), applied
// before the login screen, then gone from the start-up partition
int carried()
{
    if (std::getenv("PKEXEC_UID") || getuid() != 0) return refuse("Only the start-up service does this.", 3);
    const char *kIn = "/run/zirah-start/carry";
    std::string in = readFile(kIn, 512);
    // Where it came from, to wipe: beside the install mark on the start files' partition
    const Result where = run({"/usr/bin/bootctl", "--print-boot-path"});
    const std::string boot = trim(where.out);
    std::map<std::string, std::string> v;
    size_t pos = 0;
    while (pos < in.size()) {
        size_t nl = in.find('\n', pos);
        if (nl == std::string::npos) nl = in.size();
        const std::string line = in.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t eq = line.find('=');
        if (eq != std::string::npos && !v.count(line.substr(0, eq))) v[line.substr(0, eq)] = line.substr(eq + 1);
    }
    std::fill(in.begin(), in.end(), '\0');
    std::string language = v["language"], keyboard = v["keyboard"], variant = v["variant"], zone = v["timezone"];
    auto localeOk = [](const std::string &l) {
        if (!match(l, "^[a-z]{2,3}_[A-Z]{2}$")) return false;
        for (const char *f : {"/usr/share/i18n/SUPPORTED", "/usr/share/zirah/SUPPORTED"})
            if (("\n" + readFile(f, 1 << 20)).find("\n" + l + ".UTF-8 UTF-8") != std::string::npos) return true;
        return false;
    };
    if (!localeOk(language)) language.clear();
    if (!match(keyboard, "^[a-z]{2,8}$") || readFile("/usr/share/X11/xkb/symbols/" + keyboard, 4 << 20).empty()) { keyboard.clear(); variant.clear(); }
    if (!variant.empty() && (!match(variant, "^[A-Za-z0-9_-]{1,32}$")
                             || readFile("/usr/share/X11/xkb/symbols/" + keyboard, 4 << 20).find("xkb_symbols \"" + variant + "\"") == std::string::npos))
        variant.clear();
    if (!zone.empty() && !zoneKnown(zone)) zone.clear();
    std::string ssid, pass, psk;
    bool open = false;
    if (isHex(v["wifi-ssid"], 1, 32)) {
        ssid = fromHex(v["wifi-ssid"]);
        if (ssid.find('\0') != std::string::npos) ssid.clear();
    }
    if (!ssid.empty()) {
        if (isHex(v["wifi-passphrase"], 8, 63)) {
            pass = fromHex(v["wifi-passphrase"]);
            if (!std::all_of(pass.begin(), pass.end(), [](unsigned char c) { return c >= 0x20 && c < 0x7f; })) pass.clear();
        } else if (match(v["wifi-key"], "^[0-9a-fA-F]{64}$")) psk = v["wifi-key"];
        else open = v["wifi-open"] == "yes";
        if (pass.empty() && psk.empty() && !open) ssid.clear();
    }
    for (auto &[k, val] : v) std::fill(val.begin(), val.end(), '\0');

    std::string told;   // for Welcome (/run/zirah/carried): no password
    // ---- the Wi-Fi: iwd's own file for the network (it joins by itself) ----
    if (!ssid.empty()) {
        bool plain = true;
        for (unsigned char c : ssid) if (!std::isalnum(c) && c != ' ' && c != '_' && c != '-') plain = false;
        mkdir("/var/lib/iwd", 0700);
        const std::string file = std::string("/var/lib/iwd/") + (plain ? ssid : "=" + hexOf(ssid)) + (open ? ".open" : ".psk");
        std::string body = open ? std::string("[Settings]\nAutoConnect=true\n")
                                : "[Security]\n" + (pass.empty() ? "PreSharedKey=" + psk : "Passphrase=" + pass) + "\n";
        struct stat st{};
        if (lstat(file.c_str(), &st) != 0 && writeFile(file, body, 0600)) told += "wifi=" + hexOf(ssid) + "\n";
        else if (S_ISREG(st.st_mode)) told += "wifi=" + hexOf(ssid) + "\n";   // known here already
        std::fill(body.begin(), body.end(), '\0');
        std::fill(pass.begin(), pass.end(), '\0');
    }
    // ---- the keyboard: the login screen's and Welcome's (/etc/default/keyboard) ----
    if (!keyboard.empty()) {
        const Result r = variant.empty() ? run({kSettingsHelper, "keyboard", keyboard}) : run({kSettingsHelper, "keyboard", keyboard, variant});
        if (r.status == 0) told += "keyboard=" + keyboard + "\nvariant=" + variant + "\n";
    }
    // ---- the language: made, and the computer's (Welcome and the login screen speak it) ----
    if (!language.empty() && run({kSettingsHelper, "locale", language + ".UTF-8"}).status == 0) {
        run({kSettingsHelper, "system-locale", language});
        told += "language=" + language + "\n";
    }
    // ---- the time zone (as timedatectl would, without waiting for D-Bus) ----
    if (!zone.empty()) {
        const std::string tmp = "/etc/localtime.zirah-new";
        unlink(tmp.c_str());
        if (symlink(("../usr/share/zoneinfo/" + zone).c_str(), tmp.c_str()) == 0 && rename(tmp.c_str(), "/etc/localtime") == 0) {
            writeFile("/etc/timezone", zone + "\n", 0644);
            told += "timezone=" + zone + "\n";
        } else unlink(tmp.c_str());
    }
    mkdir("/run/zirah", 0755);
    if (!told.empty()) writeFile("/run/zirah/carried", told, 0644);

    // ---- gone from the start-up partition (zeros first: a Wi-Fi password was there) ----
    if (where.status == 0 && !boot.empty() && boot[0] == '/' && boot.find('\n') == std::string::npos)
        wipe(boot + "/loader/zirah/carry");
    wipe(kIn);
    std::printf("carried:%s\n", told.empty() ? " nothing" : "");
    return 0;
}

// ---- Try Zirah: the guest ------------------------------------------------------------------

// The guest gone: its session ended, what it left in the shared temporary
// folders deleted, its home (a tmpfs) unmounted and the account removed.
// Only an account called zirah-guest whose home is /home/zirah-guest and
// that isn't an administrator: anything else by that name is left alone.
int endGuest()
{
    if (const passwd *pw = getpwnam(kGuest)) {
        const uid_t uid = pw->pw_uid;
        const std::string home = pw->pw_dir;
        if (home != kGuestHome || uid < 1000 || uid >= 60000) return refuse("zirah-guest isn’t Try Zirah’s guest, so it was left alone.", 3);
        if (const group *g = getgrnam("sudo"))
            for (char **m = g->gr_mem; m && *m; ++m)
                if (std::string(*m) == kGuest) return refuse("zirah-guest is an administrator, so it was left alone.", 3);
        const std::string id = std::to_string(uid);
        run({"/usr/bin/loginctl", "terminate-user", kGuest});
        run({"/usr/bin/pkill", "-KILL", "-U", id});
        for (int i = 0; i < 30 && run({"/usr/bin/pgrep", "-U", id}).status == 0; ++i) usleep(100 * 1000);
        run({"/usr/bin/find", "/tmp", "/var/tmp", "/dev/shm", "-xdev", "-depth", "-user", id, "-delete"});
        const Result r = run({"/usr/sbin/userdel", "--force", kGuest});
        if (r.status != 0 && r.status != 6) return refuse(lastWords(r.out), 4);
    }
    // Its home: the tmpfs (everything in it goes with it), then the empty folder
    for (int i = 0; i < 3 && run({"/usr/bin/mountpoint", "-q", kGuestHome}).status == 0; ++i) run({"/usr/bin/umount", "--lazy", kGuestHome});
    struct stat st{};
    if (lstat(kGuestHome, &st) == 0) {
        if (S_ISDIR(st.st_mode)) run({"/usr/bin/rm", "-rf", "--one-file-system", kGuestHome});
        else unlink(kGuestHome);
    }
    unlink(kGuestMark);
    unlink(kStickChoices);
    return 0;
}

// Try Zirah: the guest made, for greetd to log in with no password (its PAM
// stack's pam_unix has nullok). Its home is a tmpfs, so nothing it does is
// written to the stick; the language and keyboard picked on the stick come
// with it, and are kept in /run/zirah/stick-choices for Install Zirah to
// carry to the computer.
int guest()
{
    if (access(kStickMark, F_OK) != 0) return refuse("Try Zirah is only for the install stick.", 3);
    std::map<std::string, std::string> v = readChoices(4096);
    const std::string language = v["language"], formats = v["formats"], keyboard = v["keyboard"], variant = v["variant"];
    const std::string zone = v["timezone"];
    if (!language.empty() && !match(language, "^[a-z]{2,3}_[A-Z]{2}$")) return refuse("That language isn’t known.", 2);
    if (!formats.empty() && !match(formats, "^[a-z]{2,3}_[A-Z]{2}$")) return refuse("Those formats aren’t known.", 2);
    if (!keyboard.empty() && !match(keyboard, "^[a-z]{2,8}$")) return refuse("That keyboard isn’t known.", 2);
    if (!variant.empty() && !match(variant, "^[A-Za-z0-9_-]{1,32}$")) return refuse("That keyboard isn’t known.", 2);
    if (!zone.empty() && !zoneKnown(zone)) return refuse("That time zone isn’t known.", 2);

    // A guest from before goes first
    if (const int r = endGuest(); r != 0) return r;

    // The groups every account gets (as zirah-users-helper add), never sudo
    std::string groups;
    for (const char *g : {"audio", "video", "render", "netdev", "bluetooth"})
        if (getgrnam(g)) groups += std::string(groups.empty() ? "" : ",") + g;
    std::vector<std::string> args{"/usr/sbin/useradd", "--no-create-home", "--home-dir", kGuestHome, "--shell", "/bin/zsh",
                                  "--comment", "Guest"};
    if (!groups.empty()) { args.push_back("--groups"); args.push_back(groups); }
    args.push_back(kGuest);
    Result r = run(args);
    if (r.status != 0) return refuse("The guest wasn’t made: " + lastWords(r.out), 4);
    auto undo = [](const std::string &why) { endGuest(); return refuse(why, 4); };
    // No password at all (not a locked one): greetd lets the guest in with none
    r = run({"/usr/bin/passwd", "--delete", kGuest});
    if (r.status != 0) return undo("The guest’s empty password wasn’t set: " + lastWords(r.out));
    const passwd *pw = getpwnam(kGuest);
    if (!pw) return undo("The guest wasn’t made.");
    const uid_t uid = pw->pw_uid;
    const gid_t gid = pw->pw_gid;

    // Its home, in memory: gone when it logs out, or at the next start
    if (mkdir(kGuestHome, 0700) != 0 && errno != EEXIST) return undo("The guest’s home couldn’t be made.");
    struct stat st{};
    if (lstat(kGuestHome, &st) != 0 || !S_ISDIR(st.st_mode)) return undo("The guest’s home couldn’t be made.");
    r = run({"/usr/bin/mount", "-t", "tmpfs", "-o",
             "mode=0700,uid=" + std::to_string(uid) + ",gid=" + std::to_string(gid) + ",nosuid,nodev,size=40%", "zirah-guest", kGuestHome});
    if (r.status != 0) return undo("The guest’s home couldn’t be made in memory: " + lastWords(r.out));
    run({"/usr/bin/cp", "-rT", "--no-preserve=ownership", "/etc/skel", kGuestHome});
    run({"/usr/bin/chown", "-R", "--no-dereference", std::to_string(uid) + ":" + std::to_string(gid), kGuestHome});

    // Its settings: the language and keyboard picked on the stick, no tour
    // (the guest card says what this is), and the language for the session
    const std::string config = std::string(kGuestHome) + "/.config/zirah";
    std::string prefs;
    if (!language.empty()) prefs += "\"region.languages\": \"" + language + "\", ";
    if (!formats.empty()) prefs += "\"region.formats\": \"" + formats + ".UTF-8\", ";
    prefs += "\"tour\": \"done\"";
    writeAsPerson(uid, gid, kGuest, config, "shell.json", "{\n    \"prefs\": { " + prefs + " }\n}\n");
    if (!keyboard.empty() && (keyboard != "us" || !variant.empty())) {
        std::string opts = "\"input/xkb_layout\": \"" + keyboard + "\"";
        if (!variant.empty()) opts += ", \"input/xkb_variant\": \"" + variant + "\"";
        writeAsPerson(uid, gid, kGuest, config, "session.json", "{\n    \"options\": { " + opts + " }\n}\n");
    }
    if (!language.empty() && run({kSettingsHelper, "locale", language + ".UTF-8"}).status == 0) {
        std::string env = "LANG=" + language + ".UTF-8\nLANGUAGE=" + language + ":" + language.substr(0, language.find('_')) + "\n";
        if (!formats.empty() && formats != language && run({kSettingsHelper, "locale", formats + ".UTF-8"}).status == 0)
            for (const char *k : {"LC_TIME", "LC_NUMERIC", "LC_MONETARY", "LC_PAPER", "LC_MEASUREMENT"}) env += std::string(k) + "=" + formats + ".UTF-8\n";
        writeAsPerson(uid, gid, kGuest, config, "session.env", env);
    }

    // "Check this computer" (the first screen's strip), or a check that asked
    // for the stick to start again: Zirah Doctor's check opens once the desktop
    // is up (the shell's XDG autostart, this guest's only sign-in)
    const bool resume = access(kCheckResume, F_OK) == 0;
    if (v["check"] == "1" || resume) {
        const std::string entry = std::string("[Desktop Entry]\nType=Application\nName=Will Zirah work on this computer?\n")
                                + "Exec=/usr/bin/zirah-doctor --page computer " + (resume ? "--resume" : "--check") + "\n"
                                + "Icon=org.zirah.Doctor\nNoDisplay=true\n";
        writeAsPerson(uid, gid, kGuest, config.substr(0, config.rfind('/')) + "/autostart", "zirah-pc-check.desktop", entry);
        if (resume) unlink(kCheckResume);
        struct stat st{};
        if (lstat("/var/lib/zirah/checks", &st) == 0 ? S_ISDIR(st.st_mode) && st.st_uid == 0 : (mkdir("/var/lib/zirah", 0755), mkdir("/var/lib/zirah/checks", 0755) == 0)) {
            std::string was;
            for (const char *k : {"language", "formats", "keyboard", "variant", "timezone"})
                if (!v[k].empty()) was += std::string(k) + "=" + v[k] + "\n";
            writeFile(kCheckTry, was, 0644);
        }
    }

    // What was picked, for Install Zirah to carry to the computer (no secrets)
    mkdir("/run/zirah", 0755);
    std::string picked;
    const std::vector<std::pair<std::string, std::string>> pairs{{"language", language}, {"formats", formats}, {"keyboard", keyboard},
                                                                 {"variant", variant}, {"timezone", zone}};
    for (const auto &[k, val] : pairs)
        if (!val.empty()) picked += k + "=" + val + "\n";
    writeFile(kStickChoices, picked, 0644);
    writeFile(kGuestMark, std::string(kGuest) + "\n", 0644);
    std::printf("%s\n", kGuest);
    return 0;
}
}   // namespace

// ---- the check of this computer the stick carried ----------------------------------------
//
// zirah-check-carried.service, at the first start after an install from a
// stick that checked this computer (zirah-install-helper writeCheck): Zirah
// Doctor's report into /var/lib/zirah/checks/<id>.json, where Doctor ›
// This computer finds it, and an add-on tried with it from the stick into
// /var/lib/zirah/addons/NAME/, before zirah-addons-link links this start's
// add-ons (it checks the image's signatures, as for any add-on, so one
// that isn't Zirah's never comes in). Both gone from the start-up partition.
int carriedCheck()
{
    if (std::getenv("PKEXEC_UID") || getuid() != 0) return refuse("Only the start-up service does this.", 3);
    const Result where = run({"/usr/bin/bootctl", "--print-boot-path"});
    std::string boot = trim(where.out);
    if (where.status != 0 || boot.empty() || boot[0] != '/' || boot.find('\n') != std::string::npos) boot.clear();
    std::string told;
    // ---- the report ----
    const char *kReport = "/run/zirah-start/check.json";
    const std::string r = readFile(kReport, zirah::checkid::kReportMost + 1);
    const std::string id = zirah::checkid::idOf(r);
    if (!r.empty() && zirah::checkid::reportOk(r, id)) {
        mkdir("/var/lib/zirah", 0755);
        mkdir("/var/lib/zirah/checks", 0755);
        if (writeFile("/var/lib/zirah/checks/" + id + ".json", r, 0644)) told += " report";
    }
    unlink(kReport);
    if (!boot.empty()) unlink((boot + "/loader/zirah/check.json").c_str());
    // ---- an add-on tried from the stick: this version's image, only ----
    const char *kAddons = "/run/zirah-start/addons";
    std::string version;
    {
        const std::string rel = readFile("/usr/lib/os-release", 16384);
        const size_t at = ("\n" + rel).find("\nIMAGE_VERSION=");
        if (at != std::string::npos) {
            version = rel.substr(at + 14, rel.find('\n', at + 14) - at - 14);
            version.erase(std::remove(version.begin(), version.end(), '"'), version.end());
        }
    }
    const std::string list = readFile(kAddons, 4096);
    size_t pos = 0;
    while (pos < list.size() && !boot.empty()) {
        size_t nl = list.find('\n', pos);
        if (nl == std::string::npos) nl = list.size();
        const std::string file = list.substr(pos, nl - pos);
        pos = nl + 1;
        const std::string suffix = "_" + version + ".raw";
        if (version.empty() || file.size() <= suffix.size() || file.compare(file.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
        const std::string name = file.substr(0, file.size() - suffix.size());
        if (!zirah::checkid::addonName(name)) continue;
        const std::string from = boot + "/loader/zirah/addons/" + file;
        struct stat st{};
        if (lstat(from.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        const std::string dir = "/var/lib/zirah/addons/" + name, to = dir + "/" + file;
        mkdir("/var/lib/zirah", 0755);
        mkdir("/var/lib/zirah/addons", 0755);
        const bool made = mkdir(dir.c_str(), 0755) == 0;
        struct stat there{};
        if (lstat(to.c_str(), &there) == 0) { unlink(from.c_str()); continue; }   // (it came another way)
        // (the start-up partition gives every file 0700: an image as zirah-updated leaves it is 0644)
        if (run({"/bin/cp", "--", from, dir + "/." + file + ".new"}).status == 0
            && chmod((dir + "/." + file + ".new").c_str(), 0644) == 0
            && rename((dir + "/." + file + ".new").c_str(), to.c_str()) == 0) {
            told += " " + name;
            unlink(from.c_str());
        } else {
            unlink((dir + "/." + file + ".new").c_str());
            if (made) rmdir(dir.c_str());   // not installed after all: as if never asked
        }
    }
    // Whatever is still there wasn't asked for, or didn't fit here: its room on the start-up partition comes back
    if (!boot.empty()) {
        const std::string left = boot + "/loader/zirah/addons";
        if (DIR *d = opendir(left.c_str())) {
            while (const dirent *e = readdir(d)) {
                const std::string n = e->d_name;
                struct stat st{};
                if (n != "." && n != ".." && lstat((left + "/" + n).c_str(), &st) == 0 && S_ISREG(st.st_mode)) unlink((left + "/" + n).c_str());
            }
            closedir(d);
        }
        rmdir(left.c_str());
    }
    unlink(kAddons);
    std::printf("carried-check:%s\n", told.empty() ? " nothing" : told.c_str());
    return 0;
}

int main(int argc, char **argv)
{
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (geteuid() != 0) return refuse("This helper runs only through pkexec.", 2);
    if (!callerAllowed()) return refuse("Only Welcome, at the first start, does this.", 3);
    // The guest goes whoever has an account (it only removes Try Zirah's guest)
    if (a.size() == 1 && a[0] == "end-guest") return endGuest();
    if (a.size() == 1 && a[0] == "carried") return carried();
    if (a.size() == 1 && a[0] == "carried-check") return carriedCheck();
    if (anyPerson()) return refuse("This computer is set up already: someone has an account.", 3);
    if (a.size() == 1 && a[0] == "guest") return guest();
    if (a.size() == 1 && a[0] == "disk-status") return disk("status");
    if (a.size() == 1 && a[0] == "make-recovery-key") return disk("make-recovery-key");
    // Only the new PIN or password: nothing is set yet that it would replace
    if (a.size() == 1 && a[0] == "set-pin") return disk("set-pin", readInput(64));
    if (a.size() == 1 && a[0] == "set-password") return disk("set-password", readInput(1024));
    if (a.size() == 1 && a[0] == "finish") return finish();
    return refuse("usage: zirah-welcome-helper disk-status | set-pin | set-password | make-recovery-key | finish | guest | end-guest", 2);
}
