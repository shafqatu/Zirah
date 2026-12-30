// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// NVIDIA's EGL and Vulkan drivers (the NVIDIA add-on), kept out of a program
// that may not use the card: one whose wall refuses NVIDIA's devices (its
// AppArmor profile, or its unit's device list), or a walled one while the
// driver has made none. Where those drivers can't open the card they run
// /usr/bin/nvidia-modprobe to make its device files: they fork, the wall
// refuses that program, and the copy calls exit() where it should call
// _exit(), so the program's own exit handlers run in a copy without its
// threads. Qt's D-Bus one crashes there: a crash report for every try, the
// window itself never stopping (R-275K8: eight from Ludo in seven seconds on
// the Acer, 29 Dec 2026; libnvidia-glsi 550.163.01 forks at +0x436e5 and
// calls exit(1) at +0x43777). Such a program can never draw on the card, so
// nothing changes on screen: Mesa's drivers draw, as they did once NVIDIA's
// had given up.
//
// NVIDIA's CUDA library does the same from cuInit (seven copies a try), and
// Qt Multimedia's FFmpeg part calls it as it starts (Ludo's sounds: seven
// crash dumps at every start on the Acer, 31 Dec 2026), as mpv's NVDEC
// would. No one variable keeps it out of both, so the walls refuse its
// libraries (AppArmor's abstractions/zirah-cuda-out); CUDA can't work in
// any wall anyway.
//
// Call it before the first graphics call (before the QGuiApplication). A
// variable the caller set is kept. What it sets stays for the programs it
// starts, which are behind the same wall (apps started through zirah-open
// start clean). Plain C++, for the launchers without Qt too.
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace zirah
{
namespace nvidiaout
{
#ifdef __linux__
// The manifests (*.json) in a folder, sorted: whether one is NVIDIA's, and
// the others' paths
inline void manifests(const char *dir, std::vector<std::string> &others, bool &nvidia)
{
    DIR *d = ::opendir(dir);
    if (!d) return;
    std::vector<std::string> names;
    while (const dirent *e = ::readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() > 5 && n.compare(n.size() - 5, 5, ".json") == 0) names.push_back(n);
    }
    ::closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        if (n.find("nvidia") != std::string::npos) nvidia = true;
        else others.push_back(std::string(dir) + '/' + n);
    }
}

// Whether this program runs under an AppArmor profile; a program that may
// not even read its own label is walled
inline bool walled()
{
    for (const char *path : {"/proc/self/attr/apparmor/current", "/proc/self/attr/current"}) {
        const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            if (errno == EACCES) return true;
            continue;
        }
        char label[64] = {};
        const ssize_t n = ::read(fd, label, sizeof label - 1);
        ::close(fd);
        if (n > 0) return std::strncmp(label, "unconfined", 10) != 0;
    }
    return false;
}
#endif
} // namespace nvidiaout

inline void keepNvidiaOut()
{
#ifdef __linux__
    std::vector<std::string> egl, vulkan;
    bool nvEgl = false, nvVulkan = false;
    // glvnd's folders and the Vulkan loader's, in their own order
    nvidiaout::manifests("/etc/glvnd/egl_vendor.d", egl, nvEgl);
    nvidiaout::manifests("/usr/share/glvnd/egl_vendor.d", egl, nvEgl);
    nvidiaout::manifests("/etc/vulkan/icd.d", vulkan, nvVulkan);
    nvidiaout::manifests("/usr/share/vulkan/icd.d", vulkan, nvVulkan);
    if (!nvEgl && !nvVulkan) return;   // no NVIDIA add-on
    const int fd = ::open("/dev/nvidiactl", O_RDWR | O_CLOEXEC | O_NOCTTY);
    if (fd >= 0) {   // the card is this program's to use
        ::close(fd);
        return;
    }
    // Refused (AppArmor: EACCES; a unit's device list: EPERM), or no device
    // files yet: then only for a walled program, which can't run
    // nvidia-modprobe to make them; any other may
    const int why = errno;
    if (why != EACCES && why != EPERM && !(why == ENOENT && nvidiaout::walled())) return;
    if (nvEgl && !egl.empty() && !std::getenv("__EGL_VENDOR_LIBRARY_FILENAMES") && !std::getenv("__EGL_VENDOR_LIBRARY_DIRS")) {
        std::string list;
        for (const std::string &f : egl) list += (list.empty() ? "" : ":") + f;
        ::setenv("__EGL_VENDOR_LIBRARY_FILENAMES", list.c_str(), 0);
    }
    if (nvVulkan) ::setenv("VK_LOADER_DRIVERS_DISABLE", "*nvidia*", 0);
#endif
}
} // namespace zirah
