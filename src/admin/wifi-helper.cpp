// zirah-wifi-helper: what the Wi-Fi switch (Quick settings, Control Panel ›
// Network) needs root for, run through pkexec (org.zirah.wifi.policy: the
// person at the computer needs no password, as with the switch itself):
//
//   zirah-wifi-helper unblock wifi|bluetooth
//       lift the radio's software blocks (rfkill), when the desktop can't
//       write /dev/rfkill itself
//   zirah-wifi-helper restart
//       restart a Wi-Fi card that stopped answering: take it out of the
//       computer's list and look for it again, as unplugging it would (PCI:
//       remove, then rescan the bus; USB: unauthorise, then authorise again),
//       then wait up to 15 s for it to come back
//
// Nothing is asked for: the helper finds the cards itself (every Wi-Fi radio
// the kernel knows, and every PCI card that calls itself a Wi-Fi card, class
// 0x0280, even one whose driver gave up), so it can't be pointed at anything
// else. A soft block stays a soft block across a restart of the card (the
// kernel keeps it by type); a hard block is the computer's own, and only its
// key or switch lifts it. docs/design.md, "When Wi-Fi stops".
#include "helperutil.h"
#include "radioswitch.h"

#include <dirent.h>
#include <limits.h>

#include <set>

using namespace helper;

namespace {
// TESTS ONLY (src/admin/tests; pkexec drops it): a folder with a made-up /sys.
// The card isn't waited for then
std::string g_root;

std::vector<std::string> entries(const std::string &dir)
{
    std::vector<std::string> out;
    if (DIR *d = opendir(dir.c_str())) {
        while (const dirent *e = readdir(d))
            if (e->d_name[0] != '.') out.push_back(dir + "/" + e->d_name);
        closedir(d);
    }
    return out;
}

std::string real(const std::string &path)
{
    char buf[PATH_MAX];
    return realpath(path.c_str(), buf) ? std::string(buf) : std::string();
}

// The Wi-Fi cards: where each is in /sys/devices
std::set<std::string> cards()
{
    std::set<std::string> out;
    for (const std::string &phy : entries(g_root + "/sys/class/ieee80211"))
        if (const std::string dev = real(phy + "/device"); !dev.empty()) out.insert(dev);
    for (const std::string &dev : entries(g_root + "/sys/bus/pci/devices"))
        if (trim(readFile(dev + "/class", 64)).rfind("0x0280", 0) == 0)
            if (const std::string at = real(dev); !at.empty()) out.insert(at);
    return out;
}

bool radioThere() { return !entries(g_root + "/sys/class/ieee80211").empty(); }

int restart()
{
    bool pci = false, any = false;
    for (const std::string &dev : cards()) {
        const std::string sub = radioswitch::subsystem(dev);
        if (sub == "pci") {
            if (writeSys(dev + "/remove", "1")) pci = any = true;
        } else if (sub == "usb") {
            // A radio hangs under one of the device's interfaces (1-4:1.0); "authorized" is the device's (1-4)
            std::string usb = dev;
            if (usb.substr(usb.rfind('/') + 1).find(':') != std::string::npos) usb = usb.substr(0, usb.rfind('/'));
            if (writeSys(usb + "/authorized", "0")) {
                if (g_root.empty()) usleep(500 * 1000);
                if (writeSys(usb + "/authorized", "1")) any = true;
            }
        }
        // Anything else is made up in software (mac80211_hwsim): nothing to restart
    }
    if (!any) return refuse("No Wi-Fi card to restart.", 3);
    if (pci) {
        if (g_root.empty()) usleep(1000 * 1000);
        if (!writeSys(g_root + "/sys/bus/pci/rescan", "1")) return refuse("The Wi-Fi card couldn’t be looked for again.", 4);
    }
    if (!g_root.empty()) return 0;
    for (int i = 0; i < 30; ++i) {
        if (radioThere()) return 0;
        usleep(500 * 1000);
    }
    return refuse("The Wi-Fi card didn’t come back.", 4);
}
}   // namespace

int main(int argc, char **argv)
{
    const std::vector<std::string> a(argv + 1, argv + argc);
    // The made-up computer of the tests: never as root, nor through pkexec
    if (!std::getenv("PKEXEC_UID") && getuid() != 0 && geteuid() != 0)
        if (const char *root = std::getenv("ZIRAH_WIFI_TEST_ROOT")) g_root = root;
    if (a.size() == 2 && a[0] == "unblock" && (a[1] == "wifi" || a[1] == "bluetooth")) {
        if (!g_root.empty()) return 0;
        return radioswitch::unblock(a[1] == "wifi" ? radioswitch::Kind::Wifi : radioswitch::Kind::Bluetooth) ? 0 : refuse("The radio’s switch can’t be reached.", 4);
    }
    if (a.size() == 1 && a[0] == "restart") return restart();
    return refuse("Usage: zirah-wifi-helper unblock wifi|bluetooth | restart", 2);
}
