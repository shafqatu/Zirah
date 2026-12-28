#pragma once
// The radio switches (rfkill) of Wi-Fi and Bluetooth as the kernel keeps them
// (/sys/class/rfkill), and lifting a software block (/dev/rfkill). Free of Qt:
// Control Panel and the desktop (NetControl, BtControl) use it, and so does
// the root helper zirah-wifi-helper (src/admin).
//
// A radio can be off two ways ("rfkill list" shows both):
//   soft: a program turned it off, or a key the kernel answers itself (a
//         laptop's aeroplane key, Fn+F3 on an Acer, goes through the kernel's
//         rfkill-input, which turns every radio off or on). Zirah lifts it.
//         systemd-rfkill keeps it from one start to the next, so a restart
//         alone doesn't bring Wi-Fi back.
//   hard: the computer itself turned it off: a switch on its side, its own
//         key wired to the card, or its firmware. Only that key or switch
//         lifts it.
// There are two kinds of switch: the card's own (cfg80211's "phy0",
// Bluetooth's "hci0"), and the laptop's own (acer-wireless, ideapad_wlan, …),
// through which the firmware can cut the card. The card's own switch says
// whether the radio really is off. Some laptops' own switches report
// "blocked" all the time while the card works (acer-wmi on some Acers), so
// the laptop's own switch counts only when no card has a switch (the card is
// gone from the computer, or its driver didn't load).
#include <dirent.h>
#include <fcntl.h>
#include <linux/rfkill.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

namespace radioswitch {

enum class Kind { Wifi, Bluetooth };

struct State
{
    bool card = false;                 // a card's own switch is there
    bool soft = false, hard = false;   // what counts (above)
    bool anySoft = false;              // any switch of the kind is soft-blocked: lifting them all can lift a hard block too
};

inline std::string firstLine(const std::string &path)
{
    std::string s;
    if (FILE *f = std::fopen(path.c_str(), "re")) {
        char buf[256];
        if (std::fgets(buf, sizeof buf, f)) s = buf;
        std::fclose(f);
    }
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

inline bool exists(const std::string &path)
{
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

// The last word of where a sysfs "subsystem" link points: ieee80211, bluetooth, pci, usb…
inline std::string subsystem(const std::string &device)
{
    char link[512];
    const ssize_t n = ::readlink((device + "/subsystem").c_str(), link, sizeof link - 1);
    if (n <= 0) return {};
    const std::string s(link, size_t(n));
    return s.substr(s.rfind('/') + 1);
}

// root: tests only, a folder with a made-up /sys
inline State read(Kind kind, const std::string &root = {})
{
    State s;
    bool otherSoft = false, otherHard = false;
    const char *type = kind == Kind::Wifi ? "wlan" : "bluetooth";
    const std::string dir = root + "/sys/class/rfkill";
    if (DIR *d = ::opendir(dir.c_str())) {
        while (const dirent *e = ::readdir(d)) {
            const std::string at = dir + "/" + e->d_name;
            if (std::string(e->d_name).rfind("rfkill", 0) != 0 || firstLine(at + "/type") != type) continue;
            const std::string name = firstLine(at + "/name");
            const bool soft = firstLine(at + "/soft") == "1", hard = firstLine(at + "/hard") == "1";
            // The card's own: named after it (phy0, hci0), and hanging under it
            const std::string cls = kind == Kind::Wifi ? "ieee80211" : "bluetooth";
            const bool own = (!name.empty() && exists(root + "/sys/class/" + cls + "/" + name)) || subsystem(at + "/device") == cls;
            if (own) {
                s.card = true;
                s.soft = s.soft || soft;
                s.hard = s.hard || hard;
            } else {
                otherSoft = otherSoft || soft;
                otherHard = otherHard || hard;
            }
            s.anySoft = s.anySoft || soft;
        }
        ::closedir(d);
    }
    if (!s.card) {
        s.soft = otherSoft;
        s.hard = otherHard;
    }
    return s;
}

// A Wi-Fi card in a PCI slot (class 0x0280: "network controller, other",
// which is what Wi-Fi cards say they are). withDriver: only one a driver took
// (one Linux has no driver for can't be brought back by restarting it)
inline bool wifiCardOnPci(const std::string &root = {}, bool withDriver = false)
{
    bool found = false;
    const std::string dir = root + "/sys/bus/pci/devices";
    if (DIR *d = ::opendir(dir.c_str())) {
        while (const dirent *e = ::readdir(d)) {
            const std::string at = dir + "/" + e->d_name;
            if (e->d_name[0] != '.' && firstLine(at + "/class").rfind("0x0280", 0) == 0 && (!withDriver || exists(at + "/driver"))) found = true;
        }
        ::closedir(d);
    }
    return found;
}

// A PCI Wi-Fi card a driver took that has lost its settings: it was reset
// behind its driver's back, or it fell off the bus. On the Acer (Intel AX200,
// 28 December) the card's memory read all ones and its PCI command register
// was back at 0 while iwlwifi kept trying, and every turn-on failed ("can not
// clear persistence bit") until the card was set up afresh: a restart of the
// computer, or zirah-wifi-helper restart. Read from the first bytes of the
// card's PCI settings (anyone may read the first 64): the maker's number all
// ones (gone), or memory switched off (command bit 1) though a driver has
// it. A card asleep on purpose (runtime "suspended": it may read all ones in
// D3cold) doesn't count
inline bool wifiCardLostSettings(const std::string &root = {})
{
    bool lost = false;
    const std::string dir = root + "/sys/bus/pci/devices";
    if (DIR *d = ::opendir(dir.c_str())) {
        while (const dirent *e = ::readdir(d)) {
            const std::string at = dir + "/" + e->d_name;
            if (e->d_name[0] == '.' || firstLine(at + "/class").rfind("0x0280", 0) != 0 || !exists(at + "/driver")) continue;
            if (firstLine(at + "/power/runtime_status") == "suspended") continue;
            unsigned char cfg[8] = {};
            const int fd = ::open((at + "/config").c_str(), O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            const ssize_t n = ::pread(fd, cfg, sizeof cfg, 0);
            ::close(fd);
            if (n != ssize_t(sizeof cfg)) continue;
            const unsigned vendor = cfg[0] | unsigned(cfg[1]) << 8;
            const unsigned command = cfg[4] | unsigned(cfg[5]) << 8;
            if (vendor == 0xffff || !(command & 0x2)) lost = true;
        }
        ::closedir(d);
    }
    return lost;
}

// Lifts every software block of the kind, as "rfkill unblock wlan" does: the
// cards' own and the laptop's own. Needs /dev/rfkill open for writing, which
// the person at the computer has (systemd's uaccess) and root has
inline bool unblock(Kind kind)
{
    const int fd = ::open("/dev/rfkill", O_WRONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return false;
    rfkill_event ev{};
    ev.op = RFKILL_OP_CHANGE_ALL;
    ev.type = kind == Kind::Wifi ? RFKILL_TYPE_WLAN : RFKILL_TYPE_BLUETOOTH;
    ev.soft = 0;
    const bool ok = ::write(fd, &ev, sizeof ev) == ssize_t(sizeof ev);
    ::close(fd);
    return ok;
}

// While a program restarts the Wi-Fi card (zirah-wifi-helper restart) it
// leaves a note in the person's runtime folder, so the desktop's menu and
// Control Panel both say "Restarting Wi-Fi…", whichever of them restarts it
// (the desktop does it unasked when the card falls over). The note holds
// "<pid> <who>": it counts while that program lives, for a minute at most
inline std::string restartNote(const std::string &runtimeDir) { return runtimeDir + "/zirah-wifi/restarting"; }

inline bool writeRestartNote(const std::string &runtimeDir, const std::string &who)
{
    const std::string dir = runtimeDir + "/zirah-wifi", note = restartNote(runtimeDir), part = note + ".part";
    ::mkdir(dir.c_str(), 0700);
    FILE *f = std::fopen(part.c_str(), "we");
    if (!f) return false;
    const bool ok = std::fprintf(f, "%d %s\n", int(::getpid()), who.c_str()) > 0;
    if (std::fclose(f) != 0 || !ok || std::rename(part.c_str(), note.c_str()) != 0) {
        ::unlink(part.c_str());
        return false;
    }
    return true;
}

// Taken away only by the one that left it
inline void removeRestartNote(const std::string &runtimeDir, const std::string &who)
{
    const std::string note = restartNote(runtimeDir), line = firstLine(note);
    const size_t sp = line.find(' ');
    if (sp != std::string::npos && line.compare(sp + 1, std::string::npos, who) == 0) ::unlink(note.c_str());
}

// Someone else (not `who`) restarting the card right now
inline bool restartingElsewhere(const std::string &runtimeDir, const std::string &who, int maxAgeSeconds = 60)
{
    const std::string note = restartNote(runtimeDir), line = firstLine(note);
    struct stat st;
    const size_t sp = line.find(' ');
    if (sp == std::string::npos || ::stat(note.c_str(), &st) != 0) return false;
    if (line.compare(sp + 1, std::string::npos, who) == 0) return false;
    if (::time(nullptr) - st.st_mtime > maxAgeSeconds) return false;
    char *end = nullptr;
    const long pid = std::strtol(line.c_str(), &end, 10);
    if (end != line.c_str() + sp || pid <= 0) return false;
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
}

}   // namespace radioswitch
