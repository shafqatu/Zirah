// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  "Why is it slow?" (board DoctorMain, slow()): what the computer is doing,
    read from the kernel, and what would help, in plain words.

    Four lanes, each from the kernel's own numbers:
      processor   /proc/stat: the share of time it wasn't idle
      memory      /proc/meminfo, counted as everywhere else (common/memory.h);
                  swap in use, and how long programs waited for memory
                  (/proc/pressure/memory)
      disk        how long programs waited for the disk (/proc/pressure/io);
                  without pressure numbers, how busy the disks were (/proc/diskstats)
      heat        the processor's thermal zone (/sys/class/thermal)

    Memory and processor time per app, grouped as Task Manager groups them:
    by the systemd unit the app runs in (app-zirah-<desktop id>-N.service,
    app-<launcher>-<id>-N.scope, a Lockers box's libpod-<id>.scope), and
    counted as Task Manager counts them (RssAnon + RssShmem of
    /proc/PID/status), so the numbers here and there agree.

    Slowing down to stay cool is said only when it can be read honestly: the
    kernel's own throttle counts (x86 thermal_throttle, its core and package counts), a processor
    cooling device at work, or the processor running well under its top speed
    while busy and hot. Otherwise nothing is said about it.

    Nothing here keeps a timer: the app reads a sample while a page shows it.
    Every reading takes a root folder, so tests feed a made-up /proc and /sys.  */
#include "memory.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QVariantList>

#include <functional>

namespace doctor::speed
{
// ---- the kernel's texts, worked out ----

struct CpuTimes
{
    quint64 total = 0, idle = 0;    // clock ticks since the start, all processors
};
/** The first line of /proc/stat ("cpu  user nice system idle iowait irq softirq steal"). */
CpuTimes parseStat(const QByteArray &procStat);
/** How busy the processor was between two readings, 0–100. */
double busyPercent(const CpuTimes &before, const CpuTimes &after);

struct Pressure
{
    bool known = false;
    double some10 = 0, some60 = 0, some300 = 0;   // percent of the time some program waited
    double full10 = 0, full60 = 0;                // … all of them did
    quint64 someTotal = 0, fullTotal = 0;         // microseconds waited, all together
};
/** A /proc/pressure/{cpu,memory,io} file: "some avg10=1.20 avg60=0.40 avg300=0.10 total=12345". */
Pressure parsePressure(const QByteArray &text);
/** The share of `usecs` that programs waited, from two totals, 0–100. */
double stallPercent(quint64 totalBefore, quint64 totalAfter, qint64 usecs);

struct Proc
{
    int pid = 0;
    uint uid = 0;
    QString comm;
    char state = 'S';
    quint64 ticks = 0;        // processor time so far (utime + stime)
    qint64 mem = 0;           // RssAnon + RssShmem, bytes (Task Manager's way)
    qint64 io = -1;           // bytes read and written so far; -1 when it isn't ours to read
    QString cgroup;           // the unified hierarchy's path ("0::/user.slice/…")
};
/** /proc/PID/stat: name, state and processor time. False for kernel threads and garbled text. */
bool parseProcStat(const QByteArray &stat, Proc *p);
/** /proc/PID/status: RssAnon + RssShmem in bytes; the real uid into *uid. */
qint64 memOfStatus(const QByteArray &status, uint *uid = nullptr);
/** /proc/PID/smaps_rollup: Pss_Anon + Pss_Shmem in bytes (or Pss when it has no parts). */
qint64 pssOfSmapsRollup(const QByteArray &text);
/** /proc/PID/io: read_bytes + write_bytes. */
qint64 ioOf(const QByteArray &text);
/** /proc/PID/cgroup: the unified hierarchy's path, or "". */
QString cgroupOf(const QByteArray &text);

/** What a process belongs to, as people know it.
 *    app        an app started from the menu, the dock or a file (id: its desktop id)
 *    autostart  something that starts at sign-in (id: its autostart file, no .desktop)
 *    windows    a Windows app (id: Zirah's id for it)
 *    box        a Lockers box (id: the container's id)
 *    user       one of the person's own services (id: the unit)
 *    service    a system service (id: the unit)
 *    process    anything else, by its own name (id: the name)  */
struct Group
{
    QString kind, id;
    QString key() const { return kind + u':' + id; }
};
Group groupOf(const QString &cgroup, const QString &comm);
/** An app's id from a systemd unit name (app-zirah-org.zirah.Notes-123456.service,
 *  app-gnome-org.gnome.Maps-4242.scope, app-org.example.Foo@ab12.service), or "". */
QString appIdOfUnit(const QString &unit);
/** podman's containers.json: container id → its name (a Lockers box is named after it). */
QHash<QString, QString> boxNames(const QByteArray &containersJson);

struct Heat
{
    double celsius = -1;          // the hottest processor zone; -1: not known
    double hotAt = -1;            // where it starts to hold itself back (its passive or hot trip point)
    bool throttleKnown = false;   // x86's counts are there
    quint64 throttleCount = 0;    // core + package throttle events, all processors
    int cooling = -1;             // processor cooling devices at work now; -1: none to read
    double speedShare = -1;       // the processors' speed now ÷ their top speed (0–1); -1: not known
};
Heat readHeat(const QString &root = {});
/** Holds itself back to stay cool, between two readings, read honestly (see the top). */
bool throttling(const Heat &before, const Heat &after, double busy);

/** /proc/diskstats: milliseconds each whole disk has been busy (io_ticks). */
QHash<QString, quint64> diskBusyMs(const QByteArray &diskstats);

struct Power
{
    bool battery = false, onBattery = false;
    int percent = 100;
    QString mode, why;           // /run/zirah/power: mode=power-saver why=low|chosen|asked
    int saverAt = 0;
};
/** /run/zirah/power, as zirah-power-helper writes it. */
Power parsePower(const QByteArray &runZirahPower);

// ---- a reading of everything at one moment ----

struct Sample
{
    qint64 at = 0;               // ms since the epoch
    CpuTimes cpu;
    zirah::Memory mem;
    Pressure cpuP, memP, ioP;
    QHash<QString, quint64> disks;
    Heat heat;
    Power power;
    QList<Proc> procs;
};
/** Reads it all (in a worker thread: it walks /proc). `procs` false leaves the processes out. */
Sample collect(const QString &root = {}, bool procs = true);

/** One point of the four lanes, between two samples. */
struct Point
{
    qint64 at = 0;
    double cpu = 0, mem = 0, disk = 0, heat = -1;
    double memWait = 0;          // percent of the time programs waited for memory
    bool swapping = false;       // swap holds something
    bool diskIsWait = true;      // disk is the wait for it (pressure); false: how busy it was
};
Point pointBetween(const Sample &a, const Sample &b);

/** What one app (a group) uses. */
struct AppUse
{
    Group group;
    qint64 mem = 0;              // bytes
    double cpu = 0;              // percent of the whole processor, between the two samples
    double io = 0;               // bytes per second read or written (the person's own only)
    int count = 0;
    bool mine = false;
    QString comm;                // the first process's own name
};
/** Every group's use between two samples, the most memory first. */
QList<AppUse> appsBetween(const Sample &a, const Sample &b);

// ---- what it means ----

/** The words for a group ("Firefox", "Debian work box"); the app gives the names it knows. */
using NameOf = std::function<QString(const AppUse &)>;

struct Cause
{
    QString id, title, text, tone;   // tone: warn | info | none
    double share = 0;                // how much it explains, for "Most of it", "Some of it", "A little"
    QVariantList actions;            // core/findings.h actions
};
/** What slows it down, between two samples (one, a few seconds apart, in a check-up;
 *  the last half minute on the page), the most first. */
QList<Cause> causes(const Sample &a, const Sample &b, const QList<AppUse> &apps, const NameOf &nameOf);
/** "Most of it", "Some of it", "A little" for each cause, by its share of the whole. */
QString howMuch(const Cause &c, const QList<Cause> &all);
/** The check-up's findings from those causes (core/findings.h), and what is fine. */
QVariantList findings(const Sample &a, const Sample &b, const QList<AppUse> &apps, const NameOf &nameOf, QVariantList *fine);

/** Lane words: "77% busy", "97% · swap in use", "apps wait for it", "93 °C". */
QString cpuWords(double busy);
QString memWords(double percent, bool swapping);
QString diskWords(double value, bool isWait);
QString heatWords(double celsius);
}
