// zirah-power-helper: the power settings that need root, for Control Panel
// › Power & Battery. Run through pkexec (polkit actions in
// org.zirah.power.policy: the person at the computer needs no password), or
// as root at startup (zirah-power.service):
//
//   zirah-power-helper mode power-saver|balanced|performance
//   zirah-power-helper on-battery mode power-saver|balanced|performance
//   zirah-power-helper on-battery saver-at 0|10|20|30|50
//   zirah-power-helper on-battery saver-now
//   zirah-power-helper on-battery background wait|go
//   zirah-power-helper on-battery deep on|off
//   zirah-power-helper on-battery refresh
//   zirah-power-helper on-battery full-screen on|off
//   zirah-power-helper game on|off [wait]
//   zirah-power-helper charge-limit on|off
//   zirah-power-helper buttons sleep|lock|nothing menu|sleep|shutdown
//   zirah-power-helper apply
//   zirah-power-helper graphics
//
// Power modes set what Zirah needs no extra service for: the processor's
// energy preference (intel_pstate and amd-pstate's EPP) and, where the
// computer has one, its platform profile. A laptop has two: one plugged in
// ("mode") and one on battery ("mode-battery", Balanced unless it was Power
// saver all along), and on battery Balanced leans to saving (balance_power).
// At "saver-at" percent (20; 0: never) Power saver comes on by itself until
// the computer is plugged in; a mode picked by hand meanwhile stands.
// The charge limit stops a laptop's battery at 80% where the battery allows
// it. All are kept in /var/lib/zirah/power.conf and applied again at every
// start, because the firmware forgets them, and whenever the charger comes or
// goes (90-zirah-power.rules starts zirah-power.service then; the shell asks
// for "refresh" when the battery reaches saver-at, which the kernel doesn't
// always tell). What's in force now is in /run/zirah/power, for everyone to
// read: mode=, why= (chosen|low|asked), on-battery=, low=, saver-at=.
// Deeper saving ("deep", on unless switched off; 0.9.9, docs/design.md, "Less
// power and less memory", option 7): on battery the parts of the computer
// that can sleep while nobody uses them do. PCI Express links save power
// (pcie_aspm powersupersave), PCI devices sleep when idle (runtime power
// management "auto"; not the NVIDIA card, which has its own rule, nor the
// drivers TLP leaves alone too: mei_me, nouveau, radeon, xhci_hcd, nor Wi-Fi
// cards: the Acer's fell over now and then, so it's ruled out, at no cost,
// since their drivers don't put them to sleep this way), the
// computer's own USB devices (wired inside: the camera, the fingerprint and
// card readers, Bluetooth) sleep when idle, though never keyboards and mice
// (HID) and never what's plugged into a socket, the NMI watchdog is off,
// written files go to the disk every 15 s instead of 5, and in Power saver
// the processor doesn't boost. What each one was is kept in
// /run/zirah/power-deep and put back on the charger, or when it's switched
// off: nothing is changed that wasn't changed here.
// In Power saver the graphics chip doesn't boost either (option 15): Intel's
// top clock goes down to its efficient one (i915 RP1, xe RPe), AMD takes its
// power-saving profile. Not while Zirah's AI answers or paints on the chip:
// zirah-power-graphics@.service runs "graphics" as each of its graphics
// units starts and after it stops (also after a crash), and the helper asks
// systemd what is up now. "graphics" takes nothing else: no words, no
// environment (as root the test root is never read), and only these sysfs
// files are written. Nor while a window is full screen (a game, a film, a
// box's screen; 0.9.10): the desktop says "full-screen on" when one goes full
// screen on battery and "off" when none is any more, kept in
// /run/zirah/power-full-screen until then or the charger. A window that's
// full screen and still costs nothing: an idle chip sleeps whatever its top
// clock. One at a time: /run/zirah/power.lock.
// The lid and the power button are logind's
// (/etc/systemd/logind.conf.d/60-zirah-power.conf); "menu" leaves the power
// button to the desktop, which shows its power menu.
#include "helperutil.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>

using namespace helper;

namespace {
const char *kState = "/var/lib/zirah/power.conf";
const char *kLogind = "/etc/systemd/logind.conf.d/60-zirah-power.conf";
const char *kNow = "/run/zirah/power";                        // what's in force (above)
const char *kPicked = "/run/zirah/power-picked";              // a mode picked by hand for this time on battery
const char *kStoreWaits = "/run/zirah/store-waits-for-power"; // app updates put off until there's power (src/store/helper)
const char *kDeep = "/run/zirah/power-deep";                  // what deeper saving changed, and what it was
const char *kFullScreen = "/run/zirah/power-full-screen";     // a window is full screen on battery (the desktop says so)
// A game plays (the shell's game mode, the Gaming board's G8): full speed
// plugged in, Balanced on battery, never saved; "wait=1": updates, Store
// updates and backups wait for it (src/updated, src/store/helper, src/backup)
const char *kGame = "/run/zirah/game-playing";
// TESTS ONLY (src/admin/tests; pkexec drops it): a folder with a made-up
// /sys, /var and /run. Nothing is run then
std::string g_root;

bool known(const std::string &mode) { return mode == "power-saver" || mode == "balanced" || mode == "performance"; }

std::map<std::string, std::string> state(const char *path = kState)
{
    std::map<std::string, std::string> s;
    const std::string text = readFile(g_root + path);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t eq = line.find('=');
        if (eq != std::string::npos) s[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    return s;
}

bool saveState(const std::map<std::string, std::string> &s)
{
    std::string out = "# Zirah's power settings (Control Panel › Power & Battery), applied at every start\n";
    for (const auto &[k, v] : s) out += k + "=" + v + "\n";
    mkdir((g_root + "/var/lib/zirah").c_str(), 0755);
    return writeFile(g_root + kState, out, 0644);
}

std::vector<std::string> entries(const std::string &dir, const std::string &prefix)
{
    std::vector<std::string> out;
    if (DIR *d = opendir(dir.c_str())) {
        while (const dirent *e = readdir(d))
            if (std::string(e->d_name).rfind(prefix, 0) == 0) out.push_back(dir + "/" + e->d_name);
        closedir(d);
    }
    return out;
}

bool has(const std::string &list, const std::string &word)
{
    const std::string padded = " " + list + " ";
    return padded.find(" " + word + " ") != std::string::npos;
}

// Written only when it says something else: every write to a processor's
// preference wakes that processor
bool setSys(const std::string &path, const std::string &value)
{
    return trim(readFile(path)) == value || writeSys(path, value);
}

// Returns how many places took it
int applyMode(const std::string &mode, bool onBattery)
{
    int done = 0;
    // The processor: every CPU policy's energy preference
    for (const std::string &policy : entries(g_root + "/sys/devices/system/cpu/cpufreq", "policy")) {
        const std::string avail = trim(readFile(policy + "/energy_performance_available_preferences"));
        if (avail.empty()) continue;
        std::string want = mode == "power-saver" ? "power" : mode == "performance" ? "performance" : onBattery && has(avail, "balance_power") ? "balance_power" : "balance_performance";
        if (!has(avail, want)) want = has(avail, "default") ? "default" : "";
        if (!want.empty() && setSys(policy + "/energy_performance_preference", want)) ++done;
    }
    // The computer's own profile (laptops' fan and power limits)
    const std::string choices = trim(readFile(g_root + "/sys/firmware/acpi/platform_profile_choices"));
    if (!choices.empty()) {
        std::string want = mode == "performance" ? "performance" : mode == "balanced" ? "balanced" : (has(choices, "low-power") ? "low-power" : "quiet");
        if (has(choices, want) && setSys(g_root + "/sys/firmware/acpi/platform_profile", want)) ++done;
    }
    return done;
}

std::string base(const std::string &path) { return path.substr(path.rfind('/') + 1); }

// AMD's table of power profiles: a line per profile, " 2 POWER_SAVING", the
// one in use marked with a * (Vega's and RDNA's tables have more columns)
bool profileLine(const std::string &line, std::string &index, std::string &name, bool &inUse)
{
    const size_t i = line.find_first_not_of(' ');
    if (i == std::string::npos || !std::isdigit(static_cast<unsigned char>(line[i]))) return false;
    size_t j = i;
    while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
    if (j >= line.size() || line[j] != ' ') return false;
    const size_t k = line.find_first_not_of(' ', j);
    if (k == std::string::npos) return false;
    size_t e = k;
    while (e < line.size() && (std::isupper(static_cast<unsigned char>(line[e])) || std::isdigit(static_cast<unsigned char>(line[e])) || line[e] == '_')) ++e;
    name = line.substr(k, e - k);
    if (std::none_of(name.begin(), name.end(), [](char c) { return std::isupper(static_cast<unsigned char>(c)); })) return false;
    index = line.substr(i, j - i);
    const size_t colon = line.find(':', e), star = line.find('*', e);
    inUse = star != std::string::npos && (colon == std::string::npos || star < colon);
    return true;
}

// The profile in use ("" if none is marked), or the index of one by name
std::string profile(const std::string &table, const std::string &wanted = {})
{
    size_t pos = 0;
    while (pos < table.size()) {
        size_t nl = table.find('\n', pos);
        if (nl == std::string::npos) nl = table.size();
        std::string index, name;
        bool inUse = false;
        if (profileLine(table.substr(pos, nl - pos), index, name, inUse) && (wanted.empty() ? inUse : name == wanted)) return index;
        pos = nl + 1;
    }
    return {};
}

// Deeper saving (above). A sysfs choice list reads "[default] performance
// powersave": its value is the one in brackets
std::string current(const std::string &path)
{
    if (base(path) == "pp_power_profile_mode") return profile(readFile(path, 65536));
    const std::string v = trim(readFile(path, 4096));
    const size_t open = v.find('['), close = v.find(']');
    return open != std::string::npos && close != std::string::npos && close > open ? v.substr(open + 1, close - open - 1) : v;
}

bool deepOn(const std::map<std::string, std::string> &s)
{
    const auto it = s.find("deep");
    return it == s.end() || it->second != "off";
}

// Zirah's AI on the graphics chip: one of its graphics units, or the cap's
// unit beside it, starting or up. Stopping counts as done: the cap's unit
// stops after the AI's (or at once when it crashes) and runs "graphics" then
bool aiOnGraphics()
{
    if (!g_root.empty()) return access((g_root + "/run/zirah/test-ai-on-graphics").c_str(), F_OK) == 0;   // (tests)
    const Result r = run({"/usr/bin/systemctl", "show", "--property=ActiveState", "--value",
                          "zirah-ai-engine-gpu.service", "zirah-ai-paint-gpu.service",
                          "zirah-power-graphics@zirah-ai-engine-gpu.service", "zirah-power-graphics@zirah-ai-paint-gpu.service"});
    for (const char *busy : {"active", "activating", "reloading"})
        for (size_t at = r.out.find(busy); at != std::string::npos; at = r.out.find(busy, at + 1))
            if ((at == 0 || r.out[at - 1] == '\n') && (at + std::strlen(busy) == r.out.size() || r.out[at + std::strlen(busy)] == '\n')) return true;
    return false;
}

// A window full screen on battery, as the desktop last said
bool fullScreen() { return access((g_root + kFullScreen).c_str(), F_OK) == 0; }

// Power saver's graphics chip (option 15): no boost, as for the processor
void graphicsWants(std::map<std::string, std::string> &want)
{
    for (const std::string &card : entries(g_root + "/sys/class/drm", "card")) {
        if (base(card).find('-') != std::string::npos) continue;               // its screens (card0-eDP-1)
        // Intel (i915): the top clock down to RP1, the efficient one, unless it's lower already
        const std::string rp1 = trim(readFile(card + "/gt_RP1_freq_mhz")), max = card + "/gt_max_freq_mhz";
        if (!rp1.empty() && std::atoi(rp1.c_str()) > 0 && std::atoi(trim(readFile(max)).c_str()) >= std::atoi(rp1.c_str())) {
            want[max] = rp1;
            continue;
        }
        // Intel (xe): the same for the render tile, down to RPe
        const std::string freq = card + "/device/tile0/gt0/freq0", rpe = trim(readFile(freq + "/rpe_freq"));
        if (!rpe.empty() && std::atoi(rpe.c_str()) > 0 && std::atoi(trim(readFile(freq + "/max_freq")).c_str()) >= std::atoi(rpe.c_str())) {
            want[freq + "/max_freq"] = rpe;
            continue;
        }
        // AMD: the power-saving profile, where the card offers one
        const std::string pp = card + "/device/pp_power_profile_mode";
        if (const std::string saving = profile(readFile(pp, 65536), "POWER_SAVING"); !saving.empty()) want[pp] = saving;
    }
}

// What deeper saving wants now: path → value (nothing plugged in or switched off)
std::map<std::string, std::string> deepWants(const std::string &mode)
{
    std::map<std::string, std::string> want;
    const std::string aspm = g_root + "/sys/module/pcie_aspm/parameters/policy";
    const std::string choices = trim(readFile(aspm, 4096));
    if (choices.find("powersupersave") != std::string::npos) want[aspm] = "powersupersave";
    else if (choices.find("powersave") != std::string::npos) want[aspm] = "powersave";
    // PCI devices: runtime power management
    static const std::vector<std::string> leftAlone{"mei_me", "nouveau", "radeon", "xhci_hcd", "nvidia"};
    for (const std::string &dev : entries(g_root + "/sys/bus/pci/devices", "")) {
        if (base(dev).empty() || base(dev)[0] == '.') continue;
        if (trim(readFile(dev + "/vendor")) == "0x10de") continue;            // NVIDIA: its own rule
        if (trim(readFile(dev + "/class")).rfind("0x0280", 0) == 0) continue;  // Wi-Fi cards ("When Wi-Fi stops")
        char link[512];
        const ssize_t n = readlink((dev + "/driver").c_str(), link, sizeof link - 1);
        const std::string drv = n > 0 ? base(std::string(link, size_t(n))) : std::string();
        if (std::find(leftAlone.begin(), leftAlone.end(), drv) != leftAlone.end()) continue;
        if (access((dev + "/power/control").c_str(), F_OK) == 0) want[dev + "/power/control"] = "auto";
    }
    // USB: the computer's own devices, wired inside ("hardwired" ports), but no keyboards and mice
    for (const std::string &dev : entries(g_root + "/sys/bus/usb/devices", "")) {
        const std::string name = base(dev);
        if (name.empty() || name[0] == '.' || name.find(':') != std::string::npos || name.rfind("usb", 0) == 0) continue;
        if (trim(readFile(dev + "/port/connect_type")) != "hardwired") continue;
        bool hid = false;
        for (const std::string &intf : entries(dev, name + ":"))
            if (trim(readFile(intf + "/bInterfaceClass")) == "03") hid = true;
        if (hid || access((dev + "/power/control").c_str(), F_OK) != 0) continue;
        want[dev + "/power/control"] = "auto";
    }
    const std::string nmi = g_root + "/proc/sys/kernel/nmi_watchdog";
    if (access(nmi.c_str(), F_OK) == 0) want[nmi] = "0";
    const std::string writeback = g_root + "/proc/sys/vm/dirty_writeback_centisecs";
    if (access(writeback.c_str(), F_OK) == 0) want[writeback] = "1500";
    // No boost in Power saver only (Intel's switch, or every other processor's)
    if (mode == "power-saver") {
        const std::string intel = g_root + "/sys/devices/system/cpu/intel_pstate/no_turbo";
        const std::string boost = g_root + "/sys/devices/system/cpu/cpufreq/boost";
        if (access(intel.c_str(), F_OK) == 0) want[intel] = "1";
        else if (access(boost.c_str(), F_OK) == 0) want[boost] = "0";
        // and the graphics chip, unless a window is full screen or the AI is on it
        if (!fullScreen() && !aiOnGraphics()) graphicsWants(want);
    }
    return want;
}

// Sets what's wanted, keeping what each was the first time, and puts back
// what's no longer wanted. Returns how many it set
int applyDeep(const std::map<std::string, std::string> &want)
{
    std::map<std::string, std::string> was;     // path → what it was before deeper saving
    const std::string text = readFile(g_root + kDeep);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        const size_t tab = line.find('\t');
        // Only what this helper writes (a file in /run is root's alone, but still)
        if (tab != std::string::npos && line.rfind(g_root + "/", 0) == 0) was[line.substr(0, tab)] = line.substr(tab + 1);
    }
    for (auto it = was.begin(); it != was.end();) {
        if (want.count(it->first)) { ++it; continue; }
        writeSys(it->first, it->second);
        it = was.erase(it);
    }
    int done = 0;
    for (const auto &[path, value] : want) {
        const std::string now = current(path);
        if (now == value) continue;
        if (!was.count(path)) {
            if (now.empty()) continue;
            if (!writeSys(path, value)) continue;          // (the firmware keeps ASPM to itself on some computers)
            was[path] = now;
        } else if (!writeSys(path, value)) {
            continue;
        }
        ++done;
    }
    std::string out;
    for (const auto &[path, value] : was) out += path + "\t" + value + "\n";
    if (out.empty()) unlink((g_root + kDeep).c_str());
    else { mkdir((g_root + "/run/zirah").c_str(), 0755); writeFile(g_root + kDeep, out, 0600); }
    return done;
}

struct Supply
{
    bool battery = false, onBattery = false;
    int percent = 100;
};

// As src/common/powerstate.h reads it (which needs Qt)
Supply supply()
{
    Supply s;
    bool plugged = false;
    int count = 0, sum = 0, charging = 0, full = 0;
    for (const std::string &ps : entries(g_root + "/sys/class/power_supply", "")) {
        if (trim(readFile(ps + "/scope")) == "Device") continue;
        const std::string type = trim(readFile(ps + "/type"));
        if (type.empty()) continue;                                // "." and ".."
        if (type != "Battery") {
            if (std::atoi(readFile(ps + "/online").c_str()) > 0) plugged = true;
            continue;
        }
        if (trim(readFile(ps + "/present")) == "0") continue;
        ++count;
        sum += std::atoi(readFile(ps + "/capacity").c_str());
        const std::string status = trim(readFile(ps + "/status"));
        if (status == "Charging") ++charging;
        if (status == "Full") ++full;
    }
    if (!count) return s;
    s.battery = true;
    s.percent = sum / count;
    s.onBattery = !plugged && !charging && full < count;
    return s;
}

std::string batteryMode(const std::map<std::string, std::string> &s)
{
    if (const auto it = s.find("mode-battery"); it != s.end() && known(it->second)) return it->second;
    const auto it = s.find("mode");
    return it != s.end() && it->second == "power-saver" ? "power-saver" : "balanced";
}

int saverAt(const std::map<std::string, std::string> &s)
{
    const auto it = s.find("saver-at");
    if (it == s.end()) return 20;
    const int n = std::atoi(it->second.c_str());
    return n < 0 || n > 50 ? 20 : n;
}

// Works out the mode for right now, sets it and says so in /run/zirah/power.
// Returns how many places took it (-1: nothing to set, a desktop computer
// nobody ever chose a mode on keeps its firmware's)
int refresh()
{
    // One at a time (the charger, Control Panel and the AI's units can come
    // together): whoever is last reads what is true last
    mkdir((g_root + "/run/zirah").c_str(), 0755);
    const int lock = open((g_root + "/run/zirah/power.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock >= 0) flock(lock, LOCK_EX);
    struct Unlock { int fd; ~Unlock() { if (fd >= 0) close(fd); } } unlock{lock};
    const auto s = state();
    const Supply now = supply();
    const auto before = state(kNow);
    std::string mode = s.count("mode") && known(s.at("mode")) ? s.at("mode") : "balanced", why = "chosen";
    const int at = saverAt(s);
    bool low = false;
    if (now.onBattery) {
        mode = batteryMode(s);
        // Low until it's plugged in, or clearly above again
        const bool was = before.count("low") && before.at("low") == "1";
        low = at > 0 && now.percent <= (was ? at + 3 : at);
        const std::string picked = trim(readFile(g_root + kPicked));
        if (known(picked)) { mode = picked; why = "asked"; }
        else if (low && mode != "power-saver") { mode = "power-saver"; why = "low"; }
        // (a game lifts the battery's Power saver, but not when the battery is low)
        else if (!low && access((g_root + kGame).c_str(), F_OK) == 0 && mode == "power-saver") { mode = "balanced"; why = "game"; }
    } else if (access((g_root + kGame).c_str(), F_OK) == 0 && mode != "power-saver") {
        // A game plugged in: Performance, unless Power saver is what the person chose for the desk
        unlink((g_root + kPicked).c_str());
        unlink((g_root + kFullScreen).c_str());
        mode = "performance";
        why = "game";
    } else {
        unlink((g_root + kPicked).c_str());
        unlink((g_root + kFullScreen).c_str());     // (the desktop says it again on battery)
    }
    mkdir((g_root + "/run/zirah").c_str(), 0755);
    writeFile(g_root + kNow, "mode=" + mode + "\nwhy=" + why + "\non-battery=" + (now.onBattery ? "1" : "0") + "\nlow=" + (low ? "1" : "0")
                        + "\nsaver-at=" + std::to_string(at) + "\n", 0644);
    if (!now.onBattery && unlink((g_root + kStoreWaits).c_str()) == 0 && g_root.empty())
        run({"/usr/bin/systemctl", "start", "--no-block", "zirah-store-update.service"});
    applyDeep(now.onBattery && deepOn(s) ? deepWants(mode) : std::map<std::string, std::string>{});
    if (!now.battery && !s.count("mode")) return -1;
    return applyMode(mode, now.onBattery);
}

int applyLimit(bool on)
{
    int done = 0;
    for (const std::string &ps : entries(g_root + "/sys/class/power_supply", "")) {
        if (trim(readFile(ps + "/type")) != "Battery" || trim(readFile(ps + "/scope")) == "Device") continue;
        const std::string end = ps + "/charge_control_end_threshold", start = ps + "/charge_control_start_threshold";
        if (access(end.c_str(), W_OK) != 0) continue;
        // The start must stay below the end: order the two writes to keep it so
        const bool hasStart = access(start.c_str(), W_OK) == 0;
        bool ok;
        if (on) { ok = setSys(end, "80"); if (hasStart) setSys(start, "75"); }
        else { if (hasStart) setSys(start, "0"); ok = setSys(end, "100"); }
        if (ok) ++done;
    }
    return done;
}

int buttons(const std::string &lid, const std::string &power)
{
    const std::string lidAction = lid == "lock" ? "lock" : lid == "nothing" ? "ignore" : "suspend";
    // "menu": logind's own answer when no desktop holds the key (the login
    // screen) is to shut down; a desktop session shows the power menu
    const std::string powerAction = power == "sleep" ? "suspend" : "poweroff";
    const std::string text =
        "# Written by Zirah (Control Panel › Power & Battery)\n"
        "# zirah-lid: " + lid + "\n"
        "# zirah-power-button: " + power + "\n"
        "[Login]\n"
        "HandleLidSwitch=" + lidAction + "\n"
        "HandleLidSwitchExternalPower=" + lidAction + "\n"
        "HandleLidSwitchDocked=ignore\n"
        "HandlePowerKey=" + powerAction + "\n";
    mkdir((g_root + "/etc/systemd/logind.conf.d").c_str(), 0755);
    if (!writeFile(g_root + kLogind, text, 0644)) return refuse("The settings couldn’t be saved.", 4);
    if (g_root.empty()) run({"/usr/bin/systemctl", "reload", "systemd-logind.service"});
    return 0;
}
}   // namespace

int main(int argc, char **argv)
{
    const std::vector<std::string> a(argv + 1, argv + argc);
    // The made-up computer of the tests: never as root, nor through pkexec
    if (!std::getenv("PKEXEC_UID") && getuid() != 0 && geteuid() != 0)
        if (const char *root = std::getenv("ZIRAH_POWER_TEST_ROOT")) g_root = root;
    if (a.size() == 2 && a[0] == "mode" && known(a[1])) {
        auto s = state();
        // The one on battery was never chosen: it stays what it is now
        if (!s.count("mode-battery") && supply().battery) s["mode-battery"] = batteryMode(s);
        s["mode"] = a[1];
        if (!saveState(s)) return 4;
        return refresh() == 0 ? refuse("This computer doesn’t offer power modes.") : 0;
    }
    if (a.size() >= 2 && a[0] == "on-battery") {
        auto s = state();
        if (a.size() == 2 && a[1] == "refresh") {
            refresh();
            return 0;
        }
        if (a.size() == 2 && a[1] == "saver-now") {
            if (!supply().onBattery) return refuse("The computer isn’t on battery.");
            mkdir((g_root + "/run/zirah").c_str(), 0755);
            if (!writeFile(g_root + kPicked, "power-saver\n", 0644)) return 4;
            return refresh() == 0 ? refuse("This computer doesn’t offer power modes.") : 0;
        }
        if (a.size() == 3 && a[1] == "mode" && known(a[2])) {
            s["mode-battery"] = a[2];
            if (!saveState(s)) return 4;
            // Chosen when the battery is already low: it holds until the computer
            // is plugged in. Chosen earlier, Power saver still comes on at saver-at
            const Supply now = supply();
            if (now.onBattery && now.percent <= saverAt(s)) {
                mkdir((g_root + "/run/zirah").c_str(), 0755);
                writeFile(g_root + kPicked, a[2] + "\n", 0644);
            } else {
                unlink((g_root + kPicked).c_str());
            }
            return refresh() == 0 ? refuse("This computer doesn’t offer power modes.") : 0;
        }
        if (a.size() == 3 && a[1] == "saver-at" && (a[2] == "0" || a[2] == "10" || a[2] == "20" || a[2] == "30" || a[2] == "50")) {
            s["saver-at"] = a[2];
            if (!saveState(s)) return 4;
            refresh();
            return 0;
        }
        if (a.size() == 3 && a[1] == "background" && (a[2] == "wait" || a[2] == "go")) {
            s["background"] = a[2];
            return saveState(s) ? 0 : 4;
        }
        // The desktop, as a window goes full screen on battery and when none is
        // any more: a game or a film keeps the whole graphics chip in Power saver
        if (a.size() == 3 && a[1] == "full-screen" && (a[2] == "on" || a[2] == "off")) {
            if (a[2] == "on" && supply().onBattery) {
                mkdir((g_root + "/run/zirah").c_str(), 0755);
                // Who said so (pkexec's own word, digits only), for anyone reading it
                std::string uid = std::getenv("PKEXEC_UID") ? std::getenv("PKEXEC_UID") : "";
                if (uid.empty() || uid.size() > 10 || !std::all_of(uid.begin(), uid.end(), [](char c) { return c >= '0' && c <= '9'; })) uid = "?";
                if (!writeFile(g_root + kFullScreen, "uid=" + uid + "\n", 0644)) return 4;
            } else {
                unlink((g_root + kFullScreen).c_str());
            }
            refresh();
            return 0;
        }
        if (a.size() == 3 && a[1] == "deep" && (a[2] == "on" || a[2] == "off")) {
            s["deep"] = a[2];
            if (!saveState(s)) return 4;
            refresh();
            return 0;
        }
    }
    // The shell, as a game starts and ends (src/shell/gamemode.cpp)
    if ((a.size() == 2 || a.size() == 3) && a[0] == "game" && (a[1] == "on" || a[1] == "off") && (a.size() == 2 || (a[1] == "on" && a[2] == "wait"))) {
        if (a[1] == "on") {
            mkdir((g_root + "/run/zirah").c_str(), 0755);
            std::string uid = std::getenv("PKEXEC_UID") ? std::getenv("PKEXEC_UID") : "";
            if (uid.empty() || uid.size() > 10 || !std::all_of(uid.begin(), uid.end(), [](char c) { return c >= '0' && c <= '9'; })) uid = "?";
            if (!writeFile(g_root + kGame, "uid=" + uid + "\nwait=" + (a.size() == 3 ? "1" : "0") + "\n", 0644)) return 4;
        } else {
            unlink((g_root + kGame).c_str());
        }
        refresh();
        return 0;
    }
    if (a.size() == 2 && a[0] == "charge-limit" && (a[1] == "on" || a[1] == "off")) {
        if (applyLimit(a[1] == "on") == 0) return refuse("This battery doesn’t take a charge limit.");
        auto s = state();
        s["charge-limit"] = a[1];
        return saveState(s) ? 0 : 4;
    }
    if (a.size() == 3 && a[0] == "buttons" && (a[1] == "sleep" || a[1] == "lock" || a[1] == "nothing")
        && (a[2] == "menu" || a[2] == "sleep" || a[2] == "shutdown"))
        return buttons(a[1], a[2]);
    // The AI's graphics engines, as they start and after they stop (src/ai)
    if (a.size() == 1 && a[0] == "graphics") {
        if ((getuid() != 0 && g_root.empty()) || std::getenv("PKEXEC_UID")) return refuse("Only the system does that.", 2);
        refresh();
        return 0;
    }
    if (a.size() == 1 && a[0] == "apply") {
        if ((getuid() != 0 && g_root.empty()) || std::getenv("PKEXEC_UID")) return refuse("Only the system does that.", 2);
        refresh();
        const auto s = state();
        if (s.count("charge-limit")) applyLimit(s.at("charge-limit") == "on");
        return 0;
    }
    return refuse("usage: zirah-power-helper mode|on-battery|charge-limit|buttons|apply …", 2);
}
