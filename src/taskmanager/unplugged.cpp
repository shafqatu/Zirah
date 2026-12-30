// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-unplugged: notes the processor time every service and app had used
// when the charger came out, and again when it comes back, so Task Manager's
// "While on battery" can say what used the battery. Nothing keeps running:
// udev starts this once for each change of the charger
// (91-zirah-unplugged.rules), it reads the cgroups' cpu.stat (which anyone
// may read), writes one small file and ends.
//
//   /run/zirah-unplugged/state.json  (0644, the newest only; tmpfs, so gone at shut-down)
//   {"v":1, "boot":"<boot id>", "onBattery":true|false,
//    "unplugged":{"at":<s>, "percent":74, "energyWh":40.2, "usage":{"<cgroup>":<µs>, …}},
//    "pluggedIn":{…the same, when it came back…}}
//
// The earliest moment counts: a second "on battery" while already on it
// changes nothing (a charger that flickers would otherwise start the count
// again). Back on the charger, the stretch's end is noted beside its start.
// Plain C++ and no Qt: it starts at every event and must be quick.
// ZIRAH_UNPLUGGED_TEST_ROOT: a made-up /sys and /proc (tests/tst_taskmanager.cpp).
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

namespace
{
std::string root;

std::string readFile(const std::string &path, size_t max = 4096)
{
    std::string out;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return out;
    char buf[4096];
    while (out.size() < max) {
        const ssize_t n = ::read(fd, buf, sizeof buf);
        if (n <= 0) break;
        out.append(buf, size_t(n));
    }
    ::close(fd);
    return out;
}
std::string trimmed(std::string s)
{
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ' || s.back() == '\r')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return s.substr(i);
}
std::string line(const std::string &path) { return trimmed(readFile(path, 256)); }

std::string jsonString(const std::string &s)
{
    std::string out = "\"";
    for (const unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += char(c);
    }
    return out + '"';
}

struct Power
{
    bool battery = false, onBattery = false;
    int percent = -1;
    double energyWh = -1;
};
// As common/powerstate.h reads it (Task Manager, the shell, Search): on battery
// means nothing powers it, no battery is charging and they aren't all full
Power power()
{
    Power p;
    const std::string dir = root + "/sys/class/power_supply";
    DIR *d = ::opendir(dir.c_str());
    if (!d) return p;
    bool plugged = false;
    int count = 0, sum = 0, charging = 0, full = 0;
    double energy = 0;
    bool energyKnown = true;
    while (dirent *e = ::readdir(d)) {
        if (e->d_name[0] == '.') continue;
        const std::string s = dir + '/' + e->d_name + '/';
        if (line(s + "scope") == "Device") continue;   // a mouse's or headphones' battery
        if (line(s + "type") != "Battery") {
            if (std::atoi(line(s + "online").c_str()) > 0) plugged = true;
            continue;
        }
        if (line(s + "present") == "0") continue;
        ++count;
        sum += std::atoi(line(s + "capacity").c_str());
        const std::string status = line(s + "status");
        if (status == "Charging") ++charging;
        if (status == "Full") ++full;
        const std::string en = line(s + "energy_now");
        if (!en.empty()) energy += std::atof(en.c_str()) / 1e6;
        else {
            const std::string ch = line(s + "charge_now"), v = line(s + "voltage_now");
            if (!ch.empty() && !v.empty()) energy += std::atof(ch.c_str()) * std::atof(v.c_str()) / 1e12;
            else energyKnown = false;
        }
    }
    ::closedir(d);
    if (!count) return p;
    p.battery = true;
    p.percent = sum / count;
    p.onBattery = !plugged && !charging && full < count;
    p.energyWh = energyKnown ? energy : -1;
    return p;
}

// Every cgroup's processor time so far, a few levels down (apps sit at the 6th)
void usage(const std::string &base, const std::string &rel, int depth, std::string &out, int &left)
{
    if (left <= 0) return;
    const std::string stat = readFile(base + rel + "/cpu.stat", 1024);
    const size_t at = stat.find("usage_usec ");
    if (at != std::string::npos) {
        const long long v = std::atoll(stat.c_str() + at + 11);
        if (out.size() > 1) out += ',';
        out += jsonString(rel.empty() ? "/" : rel) + ':' + std::to_string(v);
        --left;
    }
    if (depth >= 8) return;
    DIR *d = ::opendir((base + rel).c_str());
    if (!d) return;
    std::vector<std::string> subs;
    while (dirent *e = ::readdir(d)) {
        if (e->d_name[0] == '.' || e->d_type != DT_DIR) continue;
        subs.emplace_back(e->d_name);
    }
    ::closedir(d);
    for (const std::string &s : subs) usage(base, rel + '/' + s, depth + 1, out, left);
}

std::string snapshot(const Power &p)
{
    std::string u = "{";
    int left = 6000;
    usage(root + "/sys/fs/cgroup", "", 0, u, left);
    u += '}';
    char head[160];
    std::snprintf(head, sizeof head, "{\"at\":%lld,\"percent\":%d,\"energyWh\":%.2f,\"usage\":", static_cast<long long>(std::time(nullptr)),
                  p.percent, p.energyWh);
    return head + u + '}';
}

// The object after "key": in our own file, as it was written (strings skipped over)
std::string objectAfter(const std::string &json, const std::string &key)
{
    const size_t at = json.find('"' + key + "\":{");
    if (at == std::string::npos) return {};
    const size_t from = at + key.size() + 3;
    int depth = 0;
    bool inString = false, escaped = false;
    for (size_t i = from; i < json.size(); ++i) {
        const char c = json[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') inString = false;
            continue;
        }
        if (c == '"') inString = true;
        else if (c == '{') ++depth;
        else if (c == '}' && --depth == 0) return json.substr(from, i - from + 1);
    }
    return {};
}

bool writeAtomically(const std::string &dir, const std::string &text)
{
    const std::string tmp = dir + "/.state.json.new", file = dir + "/state.json";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (fd < 0) return false;
    ::fchmod(fd, 0644);
    size_t done = 0;
    while (done < text.size()) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        if (n <= 0) { ::close(fd); ::unlink(tmp.c_str()); return false; }
        done += size_t(n);
    }
    ::close(fd);
    return ::rename(tmp.c_str(), file.c_str()) == 0;
}
}

int main()
{
    if (const char *r = std::getenv("ZIRAH_UNPLUGGED_TEST_ROOT")) root = r;
    const char *rd = std::getenv("RUNTIME_DIRECTORY");   // systemd's RuntimeDirectory=
    const std::string dir = rd && *rd ? std::string(rd).substr(0, std::string(rd).find(':')) : "/run/zirah-unplugged";
    const Power p = power();
    if (!p.battery) return 0;   // a desktop: nothing to note
    const std::string boot = line(root + "/proc/sys/kernel/random/boot_id");
    const std::string old = readFile(dir + "/state.json", 4 << 20);
    const bool sameStart = !boot.empty() && old.find("\"boot\":" + jsonString(boot)) != std::string::npos;
    const bool wasOnBattery = sameStart && old.find("\"onBattery\":true") != std::string::npos;
    if (p.onBattery == wasOnBattery) return 0;            // nothing changed
    std::string out = "{\"v\":1,\"boot\":" + jsonString(boot);
    if (p.onBattery) {
        out += ",\"onBattery\":true,\"unplugged\":" + snapshot(p) + "}\n";
    } else {
        const std::string started = objectAfter(old, "unplugged");
        if (started.empty()) return 0;
        out += ",\"onBattery\":false,\"unplugged\":" + started + ",\"pluggedIn\":" + snapshot(p) + "}\n";
    }
    if (!writeAtomically(dir, out)) {
        std::fprintf(stderr, "zirah-unplugged: couldn't write %s/state.json: %s\n", dir.c_str(), std::strerror(errno));
        return 1;
    }
    return 0;
}
