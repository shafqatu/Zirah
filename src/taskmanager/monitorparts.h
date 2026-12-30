#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// The parts monitor.cpp and services.cpp share: one reading, one row of
// Running now, systemd's services as read, and the plain words for the
// services people meet most (words.cpp).
#include "memory.h"
#include "monitor.h"

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

struct SystemMonitor::Request
{
    bool scanDrm = false;              // look for the person's programs' DRM files again
    QHash<int, QStringList> drmFds;    // or read these (pid → /proc/<pid>/fdinfo/<n>)
    bool askNet = false;               // ask the security service
    bool readBattery = false;          // read the battery (and the unplug note)
    bool readBoxes = false;            // read podman's names of the Lockers boxes
};

struct SystemMonitor::Sample
{
    struct Proc
    {
        int pid = 0, ppid = 0, threads = 1;
        QString comm, cgroup, exe;   // exe: the program's file, only the person's own (others' can't be read)
        char state = 'S';
        quint64 ticks = 0;
        qint64 mem = 0, swap = 0;    // RssAnon + RssShmem, VmSwap (bytes)
        quint64 startTicks = 0;      // when it started, clock ticks after the computer did
        uint uid = 0;
        QString windowsApp;          // a Windows app's process (ZIRAH_WINDOWS_APP): the app's id
        QString boxApp;              // in a Lockers box: the app it was opened as (ZIRAH_BOX_APP), as told
        tmd::Place place;
    };
    struct WindowsApp { QString name, picture; };
    struct Cgroup { qint64 usage = -1, mem = -1, swap = -1; };
    QHash<QString, WindowsApp> windowsApps;
    QList<Proc> procs;
    quint64 totalTicks = 0, idleTicks = 0;
    qint64 bootTime = 0;             // seconds since 1970 (/proc/stat btime)
    QString bootId;
    zirah::Memory mem;
    QList<tmd::SwapArea> swaps;
    QList<QPair<QString, tmd::Zram>> zrams;
    quint64 netIn = 0, netOut = 0;
    QStringList netNames, addresses;
    double mhz = 0, tempC = -1, uptime = 0;
    int gpuBusy = -1;                // amdgpu's own gpu_busy_percent, where there is one
    QHash<int, QString> windowApps;  // pid → app id of a window it shows (the shell knows)
    QHash<QString, int> windowCount; // app id → its windows
    QHash<QString, Cgroup> cgroups;  // a unit's cgroup path → its counters
    QHash<QString, tmd::DrmClient> drm;   // DRM client → its engines' time so far
    QHash<QString, int> drmPid;          // … and the program it is
    bool drmScanned = false;
    QHash<int, QStringList> drmFds;
    bool netAsked = false, netOk = false;
    QHash<QString, tmd::NetApp> net;
    bool batteryRead = false, plugged = false;
    tmd::Battery battery;
    QByteArray unpluggedJson;
    bool boxesRead = false;
    QHash<QString, QString> boxNames;
    qint64 at = 0;                   // ms, monotonic
};

struct SystemMonitor::Live
{
    QString key, group;              // group: app, bg, sys
    QString name, sub, appId, icon, picture, glyph, unit, command, what, words;
    bool user = false;               // one of the person's own services
    bool mine = true;                // every program of it is the person's
    bool anyMine = false;
    bool window = false, box = false, desktop = false, others = false, autostart = false;
    QStringList paths;               // its cgroups
    QList<int> pids;
    QHash<QString, int> programs;    // name → how many
    QSet<QString> exes, comms;
    int count = 0, threads = 0, windows = 0;
    double cpu = 0;                  // % of the whole processor
    qint64 mem = 0, swap = 0;
    double net = -1, gpu = -1;       // B/s now, %; -1: can't tell
    qint64 netToday = -1;
    QString netWhy;                  // walled, together, unknown, others
    double points = 0, busy = 0;
    double cpuSeconds = 0, gpuSeconds = 0;   // so far
    QHash<QString, qint64> usageNow;         // its cgroups' processor time now (µs)
    qint64 perProcessUsec = 0;               // the processor time of what isn't in a cgroup of its own
    bool allAfter = true;                    // (for that part) every process started after the cable came out
    qint64 startedAt = 0;            // seconds since 1970: its first program's start
    quint64 earliestTicks = 0;
    QString note;                    // a program stopped, waiting for the disk…
    QString busiestInside;           // a box's busiest program
    bool canEnd = false;
};

struct SystemMonitor::Services
{
    QList<QVariantMap> units;
};

namespace tmwords
{
/** A service's name and what it does, in plain words: "" when Zirah has none of its own. */
QString unitName(const QString &unit, bool user);
QString unitWhat(const QString &unit, bool user);
/** The row's icon when it has no app icon: globe, versions, guard… (Icons.js) */
QString unitGlyph(const QString &unit);
/** Names people know for the desktop's programs */
QString processName(const QString &comm);
/** Started with Zirah and needed by it: no Stop or Restart from here */
bool kept(const QString &unit, bool user);
/** Restart, but never Stop: Security and Network guard */
bool restartOnly(const QString &unit);
}
