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
//   zirah-power-helper on-battery refresh
//   zirah-power-helper charge-limit on|off
//   zirah-power-helper buttons sleep|lock|nothing menu|sleep|shutdown
//   zirah-power-helper apply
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
// The lid and the power button are logind's
// (/etc/systemd/logind.conf.d/60-zirah-power.conf); "menu" leaves the power
// button to the desktop, which shows its power menu.
#include "helperutil.h"

#include <dirent.h>

#include <map>

using namespace helper;

namespace {
const char *kState = "/var/lib/zirah/power.conf";
const char *kLogind = "/etc/systemd/logind.conf.d/60-zirah-power.conf";
const char *kNow = "/run/zirah/power";                        // what's in force (above)
const char *kPicked = "/run/zirah/power-picked";              // a mode picked by hand for this time on battery
const char *kStoreWaits = "/run/zirah/store-waits-for-power"; // app updates put off until there's power (src/store/helper)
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
    } else {
        unlink((g_root + kPicked).c_str());
    }
    mkdir((g_root + "/run/zirah").c_str(), 0755);
    writeFile(g_root + kNow, "mode=" + mode + "\nwhy=" + why + "\non-battery=" + (now.onBattery ? "1" : "0") + "\nlow=" + (low ? "1" : "0")
                        + "\nsaver-at=" + std::to_string(at) + "\n", 0644);
    if (!now.onBattery && unlink((g_root + kStoreWaits).c_str()) == 0 && g_root.empty())
        run({"/usr/bin/systemctl", "start", "--no-block", "zirah-store-update.service"});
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
    if (!std::getenv("PKEXEC_UID"))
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
    if (a.size() == 1 && a[0] == "apply") {
        if ((getuid() != 0 && g_root.empty()) || std::getenv("PKEXEC_UID")) return refuse("Only the system does that.", 2);
        refresh();
        const auto s = state();
        if (s.count("charge-limit")) applyLimit(s.at("charge-limit") == "on");
        return 0;
    }
    return refuse("usage: zirah-power-helper mode|on-battery|charge-limit|buttons|apply …", 2);
}
